#include "daw/PitchEdits.h"

#include "daw/Takes.h"

namespace label::pitchedits
{

namespace
{
    const juce::Identifier editsId ("labelPitchEdits"), originalId ("labelPitchOriginal");

    /** "start,end,semitones;..." with enough digits to come back exactly. */
    juce::String textOf (const std::vector<Shift>& edits)
    {
        juce::StringArray parts;
        for (const auto& e : edits)
            parts.add (juce::String (e.start, 9) + "," + juce::String (e.end, 9) + "," + juce::String (e.semitones, 9));
        return parts.joinIntoString (";");
    }

    std::vector<Shift> editsFrom (const juce::String& text)
    {
        std::vector<Shift> edits;
        for (const auto& part : juce::StringArray::fromTokens (text, ";", ""))
        {
            const auto values = juce::StringArray::fromTokens (part, ",", "");
            if (values.size() == 3)
                edits.push_back ({ values[0].getDoubleValue(), values[1].getDoubleValue(), values[2].getDoubleValue() });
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

juce::String checkEdits (const te::WaveAudioClip& clip, const std::vector<Shift>& edits)
{
    if (clip.getIsReversed())
        return "A reversed clip's pitch can't be edited. Turn Reverse off first.";
    if (takes::folderIdOf (clip).isNotEmpty())
        return "A take folder's pitch can't be edited: comp it, or edit a take on its own.";

    const auto length = lengthOf (clip);
    for (size_t i = 0; i < edits.size(); ++i)
    {
        const auto& e = edits[i];
        if (! (e.start >= 0.0 && e.end <= length + 1.0e-6))
            return "A pitch edit goes inside the recording.";
        if (! (e.end - e.start >= 0.01))
            return "A pitch edit goes over at least 10 ms of the recording.";
        if (std::abs (e.semitones) > maxSemitones || ! std::isfinite (e.semitones))
            return "A note can move at most " + juce::String ((int) maxSemitones) + " semitones either way.";
        if (i > 0 && e.start < edits[i - 1].end - 1.0e-9)
            return "Pitch edits can't overlap: give them in order.";
    }
    return {};
}

void setEdits (te::WaveAudioClip& clip, std::vector<Shift> edits, juce::UndoManager* undo)
{
    edits.erase (std::remove_if (edits.begin(), edits.end(), [] (const Shift& e) { return e.semitones == 0.0; }), edits.end());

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

juce::File sync (te::WaveAudioClip& clip, const juce::File& bundle)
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

    const auto copy = copyFor (original, edits, bundle);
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
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > std::numeric_limits<int>::max() || reader->numChannels == 0)
        return false;

    juce::AudioBuffer<float> recording ((int) reader->numChannels, (int) reader->lengthInSamples);
    if (! reader->read (&recording, 0, recording.getNumSamples(), 0, true, true))
        return false;

    const auto corrected = pitchrender::render (recording, reader->sampleRate, edits, stop);
    if (corrected.getNumSamples() != recording.getNumSamples())
        return false; // stopped

    if (! target.getParentDirectory().createDirectory())
        return false;

    juce::TemporaryFile temp (target);
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (temp.getFile().createOutputStream().release());
        if (stream == nullptr)
            return false;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                       .withSampleRate (reader->sampleRate)
                                                       .withNumChannels (corrected.getNumChannels())
                                                       .withBitsPerSample (32)
                                                       .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (corrected, 0, corrected.getNumSamples()))
            return false;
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
    edits.erase (std::remove_if (edits.begin(), edits.end(), [] (const Shift& e) { return e.semitones == 0.0; }), edits.end());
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
