#include "daw/DrumFiles.h"
#include "daw/Recording.h"
#include "daw/SystemAudio.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"

namespace label::drumfiles
{

namespace
{
    /** Runs `change` on the path of each file a kit's pads or a sampler use, and writes them back. */
    juce::Result forEachFile (juce::ValueTree state, const std::function<juce::Result (juce::String&)>& change)
    {
        if (state.hasProperty (Sampler::soundProperty))
        {
            auto sound = sampler::settingsFrom (state[Sampler::soundProperty].toString());
            if (sound.file.isEmpty())
                return juce::Result::ok();

            const auto result = change (sound.file);
            if (result.wasOk())
                state.setProperty (Sampler::soundProperty, sampler::toProperty (sound), nullptr);
            return result;
        }

        auto pads = drums::padsFrom (state[DrumSampler::padsProperty].toString());

        for (auto& pad : pads)
            if (pad.file.isNotEmpty())
                if (auto result = change (pad.file); result.failed())
                    return result;

        if (const auto text = drums::toProperty (pads); text.isNotEmpty())
            state.setProperty (DrumSampler::padsProperty, text, nullptr);

        return juce::Result::ok();
    }

    juce::File fileAt (const juce::String& path, const juce::File& base)
    {
        return juce::File::isAbsolutePath (path) ? juce::File (path) : base.getChildFile (path);
    }

    /** `file` in `folder` under its own name, or a numbered one if another file has it. */
    juce::File copyInto (const juce::File& file, const juce::File& folder)
    {
        auto target = folder.getChildFile (file.getFileName());

        if (target.existsAsFile() && target.hasIdenticalContentTo (file))
            return target;

        target = folder.getNonexistentChildFile (file.getFileNameWithoutExtension(), file.getFileExtension(), false);

        if (folder.createDirectory() && file.copyFileTo (target))
            return target;

        target.deleteFile(); // part of it (a full disk)
        return {};
    }
}

juce::File readable (const juce::File& file, const juce::File& bundle, juce::AudioFormatManager& formats)
{
    if (systemaudio::isKeptAsWav (file))
        return systemaudio::wavCopy (file, bundle.getChildFile ("audio"), formats);
    if (! recording::hasWrongLength (file))
        return file;

    return recording::mendedCopy (file, bundle.getChildFile ("audio"));
}

juce::String bringIn (const juce::File& file, const juce::File& bundle)
{
    // Only its audio folder goes along with Save As: a file elsewhere in the song is copied there too.
    const auto audio = bundle.getChildFile ("audio");
    const auto placed = file.isAChildOf (audio) ? file : copyInto (file, audio);
    return placed == juce::File() ? juce::String() : placed.getRelativePathFrom (bundle).replaceCharacter ('\\', '/');
}

SavedSamples::SavedSamples (const juce::File& f)
    : folder (f), fresh (f.getSiblingFile (f.getFileName() + ".new")), old (f.getSiblingFile (f.getFileName() + ".old"))
{
    // A save that was cut off between the two moves: what it put aside goes back.
    if (old.isDirectory() && ! folder.exists())
        old.moveFileTo (folder);

    fresh.deleteRecursively();
    old.deleteRecursively();
}

SavedSamples::~SavedSamples()
{
    if (swapped)
    {
        folder.deleteRecursively();
        if (old.isDirectory())
            old.moveFileTo (folder);
    }

    fresh.deleteRecursively();
}

juce::Result SavedSamples::collect (juce::ValueTree state, const juce::File& bundle)
{
    return forEachFile (state, [&] (juce::String& path)
    {
        const auto file = fileAt (path, bundle);
        auto name = file.getFileName();

        // A missing one gets a path here too: its own ("audio/x.wav") could be another sound in
        // the song the kit is loaded into.
        if (file.existsAsFile())
        {
            const auto placed = copyInto (file, fresh);
            if (placed == juce::File())
                return juce::Result::fail ("Couldn't copy " + name + ".");
            name = placed.getFileName();
        }
        else
        {
            name = "missing " + name;
        }

        path = folder.getFileName() + "/" + name;
        return juce::Result::ok();
    });
}

juce::Result SavedSamples::put()
{
    if (folder.isDirectory() && ! folder.moveFileTo (old))
        return juce::Result::fail ("Couldn't replace " + folder.getFullPathName() + ".");

    swapped = true;

    if (fresh.isDirectory() && ! fresh.moveFileTo (folder))
        return juce::Result::fail ("Couldn't write " + folder.getFullPathName() + ".");

    return juce::Result::ok();
}

void SavedSamples::keep()
{
    swapped = false;
    old.deleteRecursively();
}

juce::Result adopt (juce::ValueTree state, const juce::File& base, const juce::File& bundle)
{
    return forEachFile (state, [&] (juce::String& path)
    {
        const auto file = fileAt (path, base);
        if (! file.existsAsFile())
            return juce::Result::ok();

        path = bringIn (file, bundle);
        if (path.isEmpty())
            return juce::Result::fail ("Couldn't copy " + file.getFileName() + " into the song.");

        return juce::Result::ok();
    });
}

} // namespace label::drumfiles
