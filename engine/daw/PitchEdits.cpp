#include "daw/PitchEdits.h"

#include "daw/AudioPitch.h"
#include "daw/Takes.h"

#include <optional>

namespace label::pitchedits
{

namespace
{
    const juce::Identifier editsId ("labelPitchEdits"), originalId ("labelPitchOriginal");

    /** "start,end,semitones;..." with enough digits to come back exactly; ",drift" after an
        edit's semitones only when it flattens (so edits made before drift keep their copies' names). */
    juce::String textOf (const std::vector<Shift>& edits)
    {
        juce::StringArray parts;
        for (const auto& e : edits)
            parts.add (juce::String (e.start, 9) + "," + juce::String (e.end, 9) + "," + juce::String (e.semitones, 9)
                       + (e.drift > 0.0 ? "," + juce::String (e.drift, 9) : juce::String()));
        return parts.joinIntoString (";");
    }

    std::vector<Shift> editsFrom (const juce::String& text)
    {
        std::vector<Shift> edits;
        for (const auto& part : juce::StringArray::fromTokens (text, ";", ""))
        {
            const auto values = juce::StringArray::fromTokens (part, ",", "");
            if (values.size() == 3 || values.size() == 4)
                edits.push_back ({ values[0].getDoubleValue(), values[1].getDoubleValue(), values[2].getDoubleValue(),
                                   values.size() == 4 ? values[3].getDoubleValue() : 0.0 });
        }
        return edits;
    }

    double lengthOf (const te::WaveAudioClip& clip)
    {
        // The original's length: a corrected copy has the same, but this works before one exists.
        const te::AudioFile file (clip.edit.engine, originalOf (clip));
        return file.isValid() ? file.getLength() : clip.getSourceLength().inSeconds();
    }

    /** What the clip plays now (Tracktion offers its source reference only on a clip it may change). */
    juce::File sourceOf (const te::WaveAudioClip& clip)
    {
        return const_cast<te::WaveAudioClip&> (clip).getSourceFileReference().getFile();
    }

    void pointAt (te::WaveAudioClip& clip, const juce::File& file)
    {
        if (clip.getSourceFileReference().getFile() != file)
            clip.state.setProperty (te::IDs::source, file.getFullPathName(), nullptr); // not an edit of its own
    }
}

bool isNothing (const Shift& edit)
{
    return edit.semitones == 0.0 && edit.drift == 0.0;
}

bool isEditsProperty (const juce::Identifier& property)
{
    return property == editsId;
}

bool isWaitingForCopy (const te::WaveAudioClip& clip, const juce::File& bundle)
{
    const auto edits = editsOf (clip);
    return ! edits.empty() && sourceOf (clip) != copyFor (originalOf (clip), edits, bundle);
}

std::vector<Shift> editsOf (const te::WaveAudioClip& clip)
{
    return editsFrom (clip.state[editsId].toString());
}

namespace
{
    juce::String check (const te::WaveAudioClip& clip, const std::vector<Shift>& edits, std::optional<double> length)
    {
        if (clip.getIsReversed())
            return "A reversed clip's pitch can't be edited. Turn Reverse off first.";
        if (takes::folderIdOf (clip).isNotEmpty())
            return "A take folder's pitch can't be edited: comp it, or edit a take on its own.";

        for (size_t i = 0; i < edits.size(); ++i)
        {
            const auto& e = edits[i];
            // A found note's end is on a 5 ms pitch frame, so a note sung to the recording's last
            // moment ends up to a frame past it: that much over is still inside.
            if (! (e.start >= 0.0 && (! length.has_value() || e.end <= *length + endSlack)))
                return "A pitch edit goes inside the recording.";
            if (! (e.end - e.start >= 0.01))
                return "A pitch edit goes over at least 10 ms of the recording.";
            if (std::abs (e.semitones) > maxSemitones || ! std::isfinite (e.semitones))
                return "A note can move at most " + juce::String ((int) maxSemitones) + " semitones either way.";
            if (! (e.drift >= 0.0 && e.drift <= 1.0))
                return "Drift is flattened by 0 to 1 (none to all of it).";
            if (i > 0 && e.start < edits[i - 1].end - 1.0e-9)
                return "Pitch edits can't overlap: give them in order.";
        }
        return {};
    }
}

juce::String checkSavedEdits (const te::WaveAudioClip& clip, const std::vector<Shift>& edits)
{
    return check (clip, edits, std::nullopt);
}

void removeUnused (te::Edit& edit, const juce::File& bundle)
{
    const auto folder = folderIn (bundle);
    if (! folder.isDirectory())
        return;

    // Every path anywhere in the song (clips, takes, comps): a take recorded over a corrected
    // clip keeps playing its copy.
    juce::StringArray used;
    std::function<void (const juce::ValueTree&)> collect = [&] (const juce::ValueTree& tree)
    {
        for (int i = 0; i < tree.getNumProperties(); ++i)
            if (const auto value = tree[tree.getPropertyName (i)].toString(); value.contains ("pitch"))
                used.add (juce::File::isAbsolutePath (value) ? juce::File (value).getFileName() : value.fromLastOccurrenceOf ("/", false, false));
        for (const auto& child : tree)
            collect (child);
    };
    collect (edit.state);

    for (auto* track : te::getAudioTracks (edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && ! editsOf (*wave).empty())
                used.add (copyFor (originalOf (*wave), editsOf (*wave), bundle).getFileName());

    for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "*.wav"))
        if (! used.contains (file.getFileName()))
            file.deleteFile();
}

juce::String checkEdits (const te::WaveAudioClip& clip, const std::vector<Shift>& edits)
{
    return check (clip, edits, lengthOf (clip));
}

void setEdits (te::WaveAudioClip& clip, std::vector<Shift> edits, juce::UndoManager* undo)
{
    edits.erase (std::remove_if (edits.begin(), edits.end(), [] (const Shift& e) { return isNothing (e); }), edits.end());

    if (edits.empty())
        clip.state.removeProperty (editsId, undo);
    else
        clip.state.setProperty (editsId, textOf (edits), undo);
}

juce::File originalOf (const te::WaveAudioClip& clip)
{
    if (clip.state.hasProperty (originalId))
        return juce::File (clip.state[originalId].toString());
    return sourceOf (clip);
}

juce::File folderIn (const juce::File& bundle)
{
    return bundle.getChildFile ("pitch");
}

juce::File copyFor (const juce::File& original, const std::vector<Shift>& edits, const juce::File& bundle)
{
    // Named by the recording (its name and size) and the edits, so a different set of edits is a
    // different copy. Not its folder or time: Save As moves the song's audio and its copies along
    // (and copying needn't keep a file's time), and the copies must still be found there.
    const auto key = original.getFileName() + "|" + juce::String (original.getSize()) + "|" + textOf (edits);
    const auto hash = juce::String::toHexString (key.hashCode64());
    return folderIn (bundle).getChildFile (original.getFileNameWithoutExtension() + "-pitch-" + hash + ".wav");
}

juce::File sync (te::WaveAudioClip& clip, const juce::File& bundle, bool compare)
{
    const auto edits = editsOf (clip);

    // The first edits (or edits redone) remember what the clip plays now as its original, outside
    // the undo history: like the swap, it follows the edits (an undone first edit must still find
    // its way back to the recording).
    if (! clip.state.hasProperty (originalId))
    {
        if (edits.empty())
            return {};
        clip.state.setProperty (originalId, clip.getSourceFileReference().getFile().getFullPathName(), nullptr);
    }

    const auto original = originalOf (clip);

    if (edits.empty())
    {
        // No edits left: back to the recording, and nothing to remember.
        pointAt (clip, original);
        clip.state.removeProperty (originalId, nullptr);
        return {};
    }

    // Comparing, it plays the recording; a copy for edits made meanwhile is still asked for, so
    // the corrected audio is there when Compare ends.
    const auto copy = copyFor (original, edits, bundle);
    if (compare)
    {
        pointAt (clip, original);
        return copy.existsAsFile() ? juce::File() : copy;
    }

    if (! copy.existsAsFile())
        return copy;

    pointAt (clip, copy);
    return {};
}

bool renderTo (const juce::File& originalIn, const std::vector<Shift>& edits, const juce::File& targetIn,
               juce::AudioFormatManager& formats, const std::function<bool()>& stop)
{
    // Private copies of the paths: juce::File paths share their text between copies (threads).
    const juce::File original (juce::String::fromUTF8 (originalIn.getFullPathName().toRawUTF8()));
    const juce::File target (juce::String::fromUTF8 (targetIn.getFullPathName().toRawUTF8()));

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (original));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0 || reader->sampleRate <= 0.0)
        return false;

    if (! target.getParentDirectory().createDirectory())
        return false;

    // Read and written a part at a time (a long recording needn't fit in memory), into a
    // temporary file moved in place at the end.
    juce::TemporaryFile temp (target);
    try
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (temp.getFile().createOutputStream().release());
        if (stream == nullptr)
            return false;
        const auto channels = (int) reader->numChannels;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                       .withSampleRate (reader->sampleRate)
                                                       .withNumChannels (channels)
                                                       .withBitsPerSample (32)
                                                       .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr)
            return false;

        // Flattening drift needs the recording's pitch curve: found again here (as the pitch view
        // found it: the same file, the same tracker), so the copy flattens what the view showed.
        std::vector<float> fix;
        if (pitchrender::flattens (edits))
        {
            const auto found = audiopitch::listen (original, formats, stop);
            if (! found.read)
                return false;
            fix = pitchrender::driftFix (edits, found.hz);
        }

        const auto done = pitchrender::render (
            [&] (juce::int64 start, int count, juce::AudioBuffer<float>& into) { return reader->read (&into, 0, count, start, true, true); },
            reader->lengthInSamples, channels, reader->sampleRate, edits,
            [&] (const juce::AudioBuffer<float>& from, int count) { return writer->writeFromAudioSampleBuffer (from, 0, count); },
            stop, fix);
        if (! done)
            return false;
    }
    catch (const std::bad_alloc&)
    {
        return false; // out of memory: the clip keeps playing its recording
    }
    return temp.overwriteTargetFileWithTemporary();
}

void relocate (te::Edit& edit, const juce::File& oldBundle, const juce::File& newBundle)
{
    for (auto* track : te::getAudioTracks (edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && wave->state.hasProperty (originalId))
                if (const juce::File original (wave->state[originalId].toString()); original.isAChildOf (oldBundle))
                    wave->state.setProperty (originalId, newBundle.getChildFile (original.getRelativePathFrom (oldBundle)).getFullPathName(), nullptr);
}

void restore (te::WaveAudioClip& clip, const juce::File& original, std::vector<Shift> edits)
{
    edits.erase (std::remove_if (edits.begin(), edits.end(), [] (const Shift& e) { return isNothing (e); }), edits.end());
    pointAt (clip, original);
    if (edits.empty())
    {
        clip.state.removeProperty (originalId, nullptr);
        clip.state.removeProperty (editsId, nullptr);
        return;
    }
    clip.state.setProperty (originalId, original.getFullPathName(), nullptr);
    clip.state.setProperty (editsId, textOf (edits), nullptr);
}

} // namespace label::pitchedits
