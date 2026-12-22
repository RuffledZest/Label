#include "daw/DrumFiles.h"
#include "dsp/DrumSampler.h"

namespace label::drumfiles
{

namespace
{
    /** Runs `change` on each pad with a file and writes the pads back. */
    juce::Result forEachFile (juce::ValueTree state, const std::function<juce::Result (drums::PadSettings&)>& change)
    {
        auto pads = drums::padsFrom (state[DrumSampler::padsProperty].toString());

        for (auto& pad : pads)
            if (pad.file.isNotEmpty())
                if (auto result = change (pad); result.failed())
                    return result;

        if (const auto text = drums::toProperty (pads); text.isNotEmpty())
            state.setProperty (DrumSampler::padsProperty, text, nullptr);

        return juce::Result::ok();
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

juce::String bringIn (const juce::File& file, const juce::File& bundle)
{
    const auto placed = file.isAChildOf (bundle) ? file : copyInto (file, bundle.getChildFile ("audio"));
    return placed == juce::File() ? juce::String() : placed.getRelativePathFrom (bundle).replaceCharacter ('\\', '/');
}

juce::Result collect (juce::ValueTree state, const juce::File& bundle, const juce::File& folder)
{
    folder.deleteRecursively();

    return forEachFile (state, [&] (drums::PadSettings& pad)
    {
        const auto file = drums::fileOf (pad, bundle);
        if (! file.existsAsFile())
            return juce::Result::ok();

        const auto placed = copyInto (file, folder);
        if (placed == juce::File())
            return juce::Result::fail ("Couldn't copy " + file.getFileName() + ".");

        pad.file = folder.getFileName() + "/" + placed.getFileName();
        return juce::Result::ok();
    });
}

juce::Result adopt (juce::ValueTree state, const juce::File& base, const juce::File& bundle)
{
    return forEachFile (state, [&] (drums::PadSettings& pad)
    {
        const auto file = drums::fileOf (pad, base);
        if (! file.existsAsFile())
            return juce::Result::ok();

        const auto path = bringIn (file, bundle);
        if (path.isEmpty())
            return juce::Result::fail ("Couldn't copy " + file.getFileName() + " into the song.");

        pad.file = path;
        return juce::Result::ok();
    });
}

} // namespace label::drumfiles
