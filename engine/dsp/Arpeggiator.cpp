#include "dsp/Arpeggiator.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace label
{

namespace
{
    constexpr double tiny = 1.0e-6;                     // beats: two times this close are one
    constexpr double lateShare = 0.25;                  // of a step: how late a chord still gets it
    constexpr double never = std::numeric_limits<double>::infinity();

    /** Random, but the same each time: a step's note depends on its number only. */
    juce::uint32 scrambled (juce::int64 n)
    {
        auto x = (juce::uint32) n * 2654435761u + 0x9e3779b9u;
        x ^= x >> 16;
        x *= 0x85ebca6bu;
        x ^= x >> 13;
        x *= 0xc2b2ae35u;
        return x ^ (x >> 16);
    }
}

void Arpeggiator::reset()
{
    numKeys = numSounding = 0;
    place = 0;
    late = false;
}

double Arpeggiator::stepBeat (const Settings& s, juce::int64 index) const
{
    return origin + (double) index * s.step + ((index & 1) != 0 ? s.swing * 0.5 * s.step : 0.0);
}

bool Arpeggiator::anyDown() const
{
    return std::any_of (keys.begin(), keys.begin() + numKeys, [] (const Key& k) { return k.down; });
}

void Arpeggiator::remove (int index)
{
    std::copy (keys.begin() + index + 1, keys.begin() + numKeys, keys.begin() + index);
    --numKeys;
}

void Arpeggiator::press (const juce::MidiMessage& m, const Settings& s, double beat, bool playing)
{
    if (numKeys > 0 && ! anyDown())
        numKeys = 0; // a new chord takes the place of a held one

    if (numKeys == 0)
    {
        place = 0;

        if (! playing && numSounding == 0)
        {
            origin = beat;
            nextStep = 0;
            lastPlayed = -1;
        }
        else if (playing && nextStep - 1 != lastPlayed && beat - stepBeat (s, nextStep - 1) < lateShare * s.step)
        {
            late = true;
            lateBeat = beat;
        }
    }

    for (int i = 0; i < numKeys; ++i)
        if (keys[(size_t) i].note == m.getNoteNumber() && keys[(size_t) i].channel == m.getChannel())
        {
            remove (i);
            break;
        }

    if (numKeys < mostKeys)
        keys[(size_t) numKeys++] = { m.getNoteNumber(), m.getChannel(), m.getFloatVelocity(), true };
}

void Arpeggiator::letGo (const juce::MidiMessage& m, bool hold)
{
    for (int i = 0; i < numKeys; ++i)
    {
        auto& k = keys[(size_t) i];
        if (k.note != m.getNoteNumber() || k.channel != m.getChannel())
            continue;

        if (hold)
            k.down = false;
        else
            remove (i);
        return;
    }
}

void Arpeggiator::endNotes (te::MidiMessageArray& out, double time)
{
    for (int i = 0; i < numSounding; ++i)
        out.addMidiMessage (juce::MidiMessage::noteOff (sounding[(size_t) i].channel, sounding[(size_t) i].note), time, te::MPESourceID());
    numSounding = 0;
}

void Arpeggiator::playStep (const Settings& s, te::MidiMessageArray& out, double time)
{
    endNotes (out, time);

    const auto play = [&] (const Key& k, int octave)
    {
        const auto note = k.note + 12 * octave;
        if (note > 127 || numSounding == mostKeys)
            return;

        out.addMidiMessage (juce::MidiMessage::noteOn (k.channel, note, k.velocity), time, te::MPESourceID());
        sounding[(size_t) numSounding++] = { note, k.channel };
    };

    const auto octaves = juce::jlimit (1, mostOctaves, s.octaves);
    const auto step = place++;

    if (s.order == chord)
    {
        for (int i = 0; i < numKeys; ++i)
            play (keys[(size_t) i], (int) (step % octaves));
        return;
    }

    auto sorted = keys;
    if (s.order != asPlayed)
        std::sort (sorted.begin(), sorted.begin() + numKeys, [] (const Key& a, const Key& b) { return a.note < b.note; });

    const auto length = (juce::int64) numKeys * octaves;
    auto at = step % length;

    if (s.order == down)
        at = length - 1 - at;
    else if (s.order == upDown && length > 1)
    {
        // The highest and lowest once each: 1 2 3 2, 1 2 3 2.
        const auto turn = step % (2 * length - 2);
        at = turn < length ? turn : 2 * length - 2 - turn;
    }
    else if (s.order == random)
        at = (juce::int64) (scrambled (step) % (juce::uint32) length);

    play (sorted[(size_t) (at % numKeys)], (int) (at / numKeys));
}

void Arpeggiator::process (const Settings& s, const Block& block, const te::MidiMessageArray& in, te::MidiMessageArray& out)
{
    out.isAllNotesOff = in.isAllNotesOff;
    if (in.isAllNotesOff)
        reset();

    // Where the block is, in beats.
    const auto start = block.playing ? block.beat : freeBeat;
    const auto end = start + block.beats;

    if (block.playing != wasPlaying || (block.playing && std::abs (start - expectedBeat) > 1.0e-3))
    {
        // Started, stopped or jumped: what sounds ends here, and keys of a clip that was left behind
        // are nobody's now.
        endNotes (out, 0.0);
        if (wasPlaying)
            reset();
        origin = block.playing ? 0.0 : start;
        nextStep = (juce::int64) std::ceil ((start - origin) / s.step - tiny);
        lastPlayed = nextStep - 2;
        late = false;
    }
    else if (! juce::exactlyEqual (s.step, lastStepLength))
    {
        nextStep = (juce::int64) std::ceil ((start - origin) / s.step - tiny);
        lastPlayed = nextStep - 1;
    }

    wasPlaying = block.playing;
    lastStepLength = s.step;
    expectedBeat = end;
    freeBeat = block.playing ? 0.0 : end;

    if (! s.hold)
        for (int i = numKeys; --i >= 0;)
            if (! keys[(size_t) i].down)
                remove (i); // Hold was turned off

    const auto perBeat = block.beats > 0.0 ? block.seconds / block.beats : 0.0;
    const auto timeOf = [&] (double beat) { return juce::jlimit (0.0, block.seconds, (beat - start) * perBeat); };
    const auto gate = juce::jlimit (0.02, 1.0, s.gate);
    int read = 0;

    for (;;)
    {
        // The next thing to happen: notes end first, then keys, then the step that hears them.
        const auto keyBeat = read < in.size() ? start + (perBeat > 0.0 ? in[read].getTimeStamp() / perBeat : 0.0) : never;
        const auto endBeat = numSounding > 0 ? offBeat : never;
        const auto playBeat = late ? lateBeat : stepBeat (s, nextStep);

        if (endBeat < end - tiny && endBeat <= keyBeat + tiny && endBeat <= playBeat + tiny)
        {
            endNotes (out, timeOf (endBeat));
            continue;
        }

        if (read < in.size() && (keyBeat <= playBeat + tiny || playBeat >= end - tiny))
        {
            const auto& m = in[read++];
            if (m.isNoteOn())
                press (m, s, keyBeat, block.playing);
            else if (m.isNoteOff())
                letGo (m, s.hold);
            else
            {
                if (m.isAllNotesOff() || m.isAllSoundOff())
                {
                    endNotes (out, m.getTimeStamp());
                    reset();
                }
                out.add (m);
            }
            continue;
        }

        if (playBeat >= end - tiny)
            break;

        if (late)
        {
            lastPlayed = nextStep - 1;
            late = false;
        }
        else
        {
            lastPlayed = numKeys > 0 ? nextStep : lastPlayed;
            ++nextStep;
        }

        if (numKeys > 0)
        {
            playStep (s, out, timeOf (playBeat));
            // A late note still ends with its step.
            offBeat = juce::jmax (playBeat + 0.02 * s.step, stepBeat (s, lastPlayed) + gate * s.step);
        }
    }
}

//==============================================================================
const char* ArpeggiatorPlugin::xmlTypeName = "labelArpeggiator";

const std::array<ArpeggiatorPlugin::Rate, 8>& ArpeggiatorPlugin::rates()
{
    static const std::array<Rate, 8> list { { { 2.0, "1/2" }, { 1.0, "1/4" }, { 2.0 / 3.0, "1/4 triplet" }, { 0.5, "1/8" },
                                              { 1.0 / 3.0, "1/8 triplet" }, { 0.25, "1/16" }, { 1.0 / 6.0, "1/16 triplet" }, { 0.125, "1/32" } } };
    return list;
}

double ArpeggiatorPlugin::stepBeats (int rate, int denominator)
{
    return rates()[(size_t) juce::jlimit (0, (int) rates().size() - 1, rate)].quarters * denominator / 4.0;
}

ArpeggiatorPlugin::ArpeggiatorPlugin (te::PluginCreationInfo info)
    : te::Plugin (info)
{
    const auto share = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };

    rateParam = add (rate, "rate", "Rate", { 0.0f, (float) rates().size() - 1.0f, 1.0f }, 5.0f,
                     [] (float v) { return juce::String (rates()[(size_t) juce::jlimit (0, (int) rates().size() - 1, juce::roundToInt (v))].name); });
    orderParam = add (order, "order", "Order", { 0.0f, 5.0f, 1.0f }, 0.0f, [] (float v)
                      { return juce::StringArray { "Up", "Down", "Up and down", "As played", "Random", "Chord" }[juce::roundToInt (v)]; });
    octavesParam = add (octaves, "octaves", "Octaves", { 1.0f, 4.0f, 1.0f }, 1.0f, [] (float v) { return juce::String (juce::roundToInt (v)); });
    gateParam = add (gate, "gate", "Length", { 0.05f, 1.0f }, 0.6f, share);
    swingParam = add (swing, "swing", "Swing", { 0.0f, 1.0f }, 0.0f, share);
    holdParam = add (hold, "hold", "Hold", { 0.0f, 1.0f, 1.0f }, 0.0f, [] (float v) { return juce::String (v >= 0.5f ? "On" : "Off"); });
}

te::AutomatableParameter::Ptr ArpeggiatorPlugin::add (juce::CachedValue<float>& value, const char* id, const char* name, juce::NormalisableRange<float> range,
                                                      float byDefault, std::function<juce::String (float)> text)
{
    value.referTo (state, id, getUndoManager(), byDefault);
    auto param = addParam (id, name, range, std::move (text), [] (const juce::String& s) { return s.getFloatValue(); });
    param->attachToCurrentValue (value);
    return param;
}

ArpeggiatorPlugin::~ArpeggiatorPlugin()
{
    notifyListenersOfDeletion();
    for (auto* p : { &rateParam, &orderParam, &octavesParam, &gateParam, &swingParam, &holdParam })
        (*p)->detachFromCurrentValue();
}

void ArpeggiatorPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    made.reserve (512);
    position = std::make_unique<tracktion::tempo::Sequence::Position> (te::createPosition (edit.tempoSequence));
    forget = true;
}

void ArpeggiatorPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, rate, order, octaves, gate, swing, hold);

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void ArpeggiatorPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.bufferForMidiMessages == nullptr || fc.bufferNumSamples <= 0 || position == nullptr)
        return;

    if (forget.exchange (false))
        arp.reset();

    const auto seconds = fc.bufferNumSamples / sampleRate;
    const auto from = fc.editTime.getStart();
    position->set (from);
    const auto beat = position->getBeats().inBeats();
    const auto denominator = position->getTimeSignature().denominator;
    position->set (from + tracktion::TimeDuration::fromSeconds (seconds));

    Arpeggiator::Settings s;
    s.step = stepBeats (juce::roundToInt (rateParam->getCurrentValue()), denominator);
    s.order = juce::roundToInt (orderParam->getCurrentValue());
    s.octaves = juce::roundToInt (octavesParam->getCurrentValue());
    s.gate = gateParam->getCurrentValue();
    s.swing = swingParam->getCurrentValue();
    s.hold = holdParam->getCurrentValue() >= 0.5f;

    made.clear();
    arp.process (s, { beat, position->getBeats().inBeats() - beat, seconds, fc.isPlaying && ! fc.isScrubbing }, *fc.bufferForMidiMessages, made);
    fc.bufferForMidiMessages->swapWith (made);
}

} // namespace label
