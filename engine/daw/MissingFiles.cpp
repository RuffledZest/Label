#include "daw/MissingFiles.h"

#include <algorithm>

#include "daw/ClipTempo.h"
#include "daw/PitchEdits.h"
#include "daw/Recording.h"
#include "daw/Takes.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"

namespace label::missingfiles
{

std::vector<Missing> find (te::Edit& edit, const juce::File& bundle)
{
    std::vector<Missing> all;
    const auto add = [&] (const juce::File& file, const juce::String& clip, double seconds)
    {
        if (file == juce::File() || file.existsAsFile())
            return;
        auto same = std::find_if (all.begin(), all.end(), [&] (const Missing& m) { return m.file == file; });
        if (same == all.end())
            same = all.insert (all.end(), { file, {}, 0 });
        same->clips.addIfNotAlreadyThere (clip);
        same->seconds = std::max (same->seconds, seconds);
    };

    for (auto* track : te::getAudioTracks (edit))
    {
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
            {
                // Its own recording: a clip with pitch edits plays a corrected copy, made from it. A
                // reversed or repeating clip uses another part of the file than its edges say: any length.
                const auto position = wave->getPosition();
                const auto plain = ! wave->getIsReversed() && ! wave->isLooping();
                add (pitchedits::originalOf (*wave), wave->getName(),
                     plain ? (position.getOffset() + position.getLength()).inSeconds() * cliptempo::speedOf (*wave) : 0.0);
            }

        for (const auto& folder : takes::foldersOf (*track))
            for (const auto& take : folder.takes)
                add (take.file, folder.name.isNotEmpty() ? folder.name : take.name, 0.0);

        for (auto* plugin : track->pluginList)
        {
            if (auto* drums = dynamic_cast<DrumSampler*> (plugin))
                for (const auto& pad : drums->pads())
                    if (pad.file.isNotEmpty())
                        add (drums::fileOf (pad, bundle), track->getName() + ": " + pad.name, 0.0);
            if (auto* sampler = dynamic_cast<Sampler*> (plugin))
                if (const auto sound = sampler->sound(); sound.file.isNotEmpty())
                    add (sampler::fileOf (sound, bundle), track->getName(), 0.0);
        }
    }

    return all;
}

juce::Result canReplace (const Missing& missing, const juce::File& candidate, juce::AudioFormatManager& formats)
{
    // The song knows it by its name, ending included, and the ending says how to read it.
    if (! candidate.hasFileExtension (missing.file.getFileExtension()))
        return juce::Result::fail ("Choose a " + missing.file.getFileExtension() + " file, as " + missing.file.getFileName() + " was.");

    if (recording::isCutOff (candidate)) // JUCE's reader can crash on one
        return juce::Result::fail (candidate.getFileName() + " was cut off while it was being recorded.");

    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (candidate));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0)
        return juce::Result::fail (candidate.getFileName() + " isn't an audio file " LABEL_PRODUCT_NAME " can read.");

    // A little short is fine: a clip's end can be past its file's by a rounding.
    if ((double) reader->lengthInSamples / reader->sampleRate < missing.seconds - 0.1)
        return juce::Result::fail (candidate.getFileName() + " is shorter than what the song plays of " + missing.file.getFileName() + ".");

    return juce::Result::ok();
}

std::vector<juce::File> lookIn (const juce::File& folder, const std::vector<Missing>& wanted, juce::AudioFormatManager& formats, const std::atomic<bool>& stop)
{
    std::vector<juce::File> found (wanted.size());
    auto left = wanted.size();

    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::no))
    {
        if (stop || left == 0)
            break;

        const auto file = entry.getFile();
        const auto name = file.getFileName();
        for (size_t i = 0; i < wanted.size(); ++i)
            if (found[i] == juce::File() && name.equalsIgnoreCase (wanted[i].file.getFileName()) && canReplace (wanted[i], file, formats).wasOk())
            {
                found[i] = file;
                --left;
            }
    }

    return found;
}

juce::Result putBack (const Missing& missing, const juce::File& found, const juce::File& bundle)
{
    const auto& target = missing.file;
    if (! target.isAChildOf (bundle))
        return juce::Result::fail (target.getFullPathName() + " isn't in the song's folder: put the file there yourself.");
    if (target.existsAsFile())
        return juce::Result::ok(); // back already

    if (! target.getParentDirectory().createDirectory())
        return juce::Result::fail (LABEL_PRODUCT_NAME " couldn't make the folder " + target.getParentDirectory().getFullPathName() + ".");

    // Under another name until it's whole, so the song never plays half a file.
    juce::TemporaryFile copy (target);
    if (! found.copyFileTo (copy.getFile()) || target.existsAsFile() || ! copy.getFile().moveFileTo (target))
        return juce::Result::fail (LABEL_PRODUCT_NAME " couldn't copy " + found.getFileName() + " into the song.");

    return juce::Result::ok();
}

} // namespace label::missingfiles
