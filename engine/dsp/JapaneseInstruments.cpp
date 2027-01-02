#include "dsp/JapaneseInstruments.h"

namespace label
{

namespace
{
    constexpr float quietestDb = -60.0f; // and silent there
}

const juce::Identifier ModelledInstrument::instrumentProperty ("instrument");
const char* PluckedInstrument::xmlTypeName = "labelPlucked";
const char* FluteInstrument::xmlTypeName = "labelFlute";

// ---- What they share ----------------------------------------------------------------------------

ModelledInstrument::ModelledInstrument (te::PluginCreationInfo info, std::vector<Known> instruments, float normalRoom)
    : te::Plugin (info), known (std::move (instruments))
{
    levelValue.referTo (state, "level", getUndoManager(), 0.0f);
    level = addParam ("level", TRANS ("Level"), { quietestDb, 12.0f },
                      [] (float v) { return v <= quietestDb ? juce::String ("-inf dB") : juce::String (v, 1) + " dB"; },
                      [] (const juce::String& s) { return s.getFloatValue(); });
    level->attachToCurrentValue (levelValue);
    room = addShare (roomValue, "room", "Room", normalRoom);
    readInstrument();
}

ModelledInstrument::~ModelledInstrument()
{
    level->detachFromCurrentValue();
    room->detachFromCurrentValue();
}

te::AutomatableParameter::Ptr ModelledInstrument::addShare (juce::CachedValue<float>& value, const char* id, const char* name, float normal)
{
    value.referTo (state, id, getUndoManager(), normal);
    auto param = addParam (id, TRANS (name), { 0.0f, 1.0f },
                           [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; },
                           [] (const juce::String& s) { return s.getFloatValue() / 100.0f; });
    param->attachToCurrentValue (value);
    return param;
}

juce::String ModelledInstrument::nameNow() const
{
    return TRANS (known[(size_t) instrument()].name);
}

/** One a later Label has plays as the first here, and keeps its own name in the song. */
void ModelledInstrument::readInstrument()
{
    const auto id = state[instrumentProperty].toString();
    int found = 0;
    for (size_t i = 0; i < known.size(); ++i)
        if (id == known[i].id)
            found = (int) i;
    which = found;
}

void ModelledInstrument::setInstrument (const juce::String& id, juce::UndoManager* um)
{
    state.setProperty (instrumentProperty, id, um);
}

void ModelledInstrument::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    te::Plugin::valueTreePropertyChanged (tree, property);
    if (tree != state)
        return;
    if (property == instrumentProperty)
        readInstrument();
    else if (property == te::IDs::enabled)
        forget = true; // off, it isn't run: what sounded would go on where it stopped
}

void ModelledInstrument::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, levelValue, roomValue);
    if (v.hasProperty (instrumentProperty))
        state.setProperty (instrumentProperty, v[instrumentProperty], getUndoManager());
    else
        state.removeProperty (instrumentProperty, getUndoManager());
    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void ModelledInstrument::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    dry.assign ((size_t) juce::jmax (512, info.blockSizeSamples), 0.0f);
    prepareModel (sampleRate);
    reverb.setSampleRate (sampleRate);
    reverb.reset();
    roomNow = -1.0f;
    bend = wheel = 0.0;
    expression = 1.0;
    gain.reset (sampleRate, 0.02);
    played.prepare (sampleRate, edit, PlayedLevel::Hears::volume); // expression: modelGain and the flutes' breath
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (level->getCurrentValue(), quietestDb) * modelGain());
}

void ModelledInstrument::render (float* out, int count)
{
    if (count > 0)
        renderModel (out, count);
}

void ModelledInstrument::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;

    auto& buffer = *fc.destBuffer;
    buffer.clear (fc.bufferStartSample, fc.bufferNumSamples); // an instrument's sound replaces what came in
    if (buffer.getNumChannels() < 2 || dry.empty())
        return;

    if (forget.exchange (false))
    {
        clearModel();
        reverb.reset();
        bend = wheel = 0.0;
        expression = 1.0;
    }

    if (const auto r = room->getCurrentValue(); ! juce::exactlyEqual (r, roomNow))
    {
        juce::Reverb::Parameters p;
        p.roomSize = 0.62f;
        p.damping = 0.45f;
        p.width = 1.0f;
        p.dryLevel = 0.5f;          // juce::Reverb doubles it
        p.wetLevel = 0.5f * r;
        reverb.setParameters (p);
        roomNow = r;
    }

    if (fc.bufferForMidiMessages != nullptr && fc.bufferForMidiMessages->isAllNotesOff)
        fadeModel(); // playback jumped or stopped

    // A block may be longer than was said: it is done in parts.
    const auto* notes = fc.bufferForMidiMessages;
    int nextNote = 0;
    for (int from = 0; from < fc.bufferNumSamples;)
    {
        const auto count = juce::jmin ((int) dry.size(), fc.bufferNumSamples - from);
        juce::FloatVectorOperations::clear (dry.data(), count);
        int done = 0;

        // Up to each message, then let it act: a note starts on its own frame.
        for (; notes != nullptr && nextNote < notes->size(); ++nextNote)
        {
            const auto& m = (*notes)[nextNote];
            const auto at = juce::jlimit (0, fc.bufferNumSamples - 1, juce::roundToInt (m.getTimeStamp() * sampleRate)) - from;
            if (at >= count)
                break;
            const auto here = juce::jmax (done, at);
            render (dry.data() + done, here - done);
            done = here;

            if (m.isPitchWheel())
                bend = 2.0 * (m.getPitchWheelValue() - 8192) / 8192.0;
            else if (m.isControllerOfType (1))
                wheel = m.getControllerValue() / 127.0;
            else if (m.isControllerOfType (11))
                expression = m.getControllerValue() / 127.0;
            else if (m.isAllSoundOff())
                fadeModel();
            else
                handleNote (m);
        }
        render (dry.data() + done, count - done);

        auto* left = buffer.getWritePointer (0, fc.bufferStartSample + from);
        auto* right = buffer.getWritePointer (1, fc.bufferStartSample + from);
        gain.setTargetValue (juce::Decibels::decibelsToGain (level->getCurrentValue(), quietestDb) * modelGain());
        for (int i = 0; i < count; ++i)
            left[i] = right[i] = dry[(size_t) i] * gain.getNextValue();
        reverb.processStereo (left, right, count);
        from += count;
    }
    played.apply (fc);
}

// ---- Strings ------------------------------------------------------------------------------------

PluckedInstrument::PluckedInstrument (te::PluginCreationInfo info)
    : ModelledInstrument (info, { { "koto", "Koto" }, { "shamisen", "Shamisen" }, { "biwa", "Biwa" } }, 0.35f)
{
    buzz = addShare (buzzValue, "buzz", "Buzz", 0.5f);
    ring = addShare (ringValue, "ring", "Ring", 0.5f);
}

PluckedInstrument::~PluckedInstrument()
{
    notifyListenersOfDeletion();
    buzz->detachFromCurrentValue();
    ring->detachFromCurrentValue();
}

PluckedStrings::Settings PluckedInstrument::settings() const
{
    return { instrument(), buzz->getCurrentValue(), ring->getCurrentValue(), bend };
}

void PluckedInstrument::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, buzzValue, ringValue);
    ModelledInstrument::restorePluginStateFromValueTree (v);
}

void PluckedInstrument::handleNote (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        strings.noteOn (settings(), m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())
        strings.noteOff (m.getNoteNumber());
    else if (m.isControllerOfType (64))
        strings.setPedal (m.getControllerValue() >= 64);
    else if (m.isAllNotesOff())
        strings.releaseAll();
}

// ---- Flutes -------------------------------------------------------------------------------------

FluteInstrument::FluteInstrument (te::PluginCreationInfo info)
    : ModelledInstrument (info, { { "shakuhachi", "Shakuhachi" }, { "shinobue", "Shinobue" } }, 0.45f)
{
    breath = addShare (breathValue, "breath", "Breath", 0.5f);
    vibrato = addShare (vibratoValue, "vibrato", "Vibrato", 0.5f);
}

FluteInstrument::~FluteInstrument()
{
    notifyListenersOfDeletion();
    breath->detachFromCurrentValue();
    vibrato->detachFromCurrentValue();
}

void FluteInstrument::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, breathValue, vibratoValue);
    ModelledInstrument::restorePluginStateFromValueTree (v);
}

void FluteInstrument::handleNote (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        flute.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())
        flute.noteOff (m.getNoteNumber());
    else if (m.isControllerOfType (64))
        flute.setPedal (m.getControllerValue() >= 64);
    else if (m.isAllNotesOff())
        flute.releaseAll();
}

void FluteInstrument::renderModel (float* out, int count)
{
    // The mod wheel adds vibrato to the knob's.
    flute.render ({ instrument(), breath->getCurrentValue(), vibrato->getCurrentValue() + wheel, bend, expression }, out, count);
}

} // namespace label
