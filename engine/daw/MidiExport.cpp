#include "daw/MidiExport.h"
#include "daw/ClipLoop.h"
#include "daw/Controllers.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/SafeWrite.h"
#include "daw/Sends.h"
#include "daw/Tempo.h"
#include "daw/Vocals.h"
#include "dsp/DrumSampler.h"

#include <map>
#include <set>

namespace label::midiexport
{

std::optional<juce::MidiFile> songToMidi (te::Edit& edit, juce::String& error)
{
    auto& tempos = edit.tempoSequence;
    const auto* sig = tempos.getTimeSig (0);
    const auto denominator = sig != nullptr ? sig->denominator.get() : 4;
    const auto numerator = sig != nullptr ? sig->numerator.get() : 4;

    // Tracktion's beat is the time signature's note; a MIDI file counts quarter notes.
    const auto quarters = 4.0 / juce::jmax (1, denominator);
    const auto ticksAtTime = [&] (tracktion::TimePosition t)
    {
        return std::round (tempos.toBeats (t).inBeats() * quarters * ticksPerQuarterNote);
    };

    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticksPerQuarterNote);

    // The conductor track: time signature, then each tempo (in quarter notes a minute).
    juce::MidiMessageSequence conductor;
    conductor.addEvent (juce::MidiMessage::textMetaEvent (3, edit.getName()), 0);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (numerator, denominator), 0);
    for (const auto& meter : tempo::metersOf (edit)) // changes along the song (arranging step 2)
        if (meter.beat > 0)
            conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (meter.numerator, denominator),
                                std::round (meter.beat * quarters * ticksPerQuarterNote));
    for (const auto& change : tempo::stepsOf (edit)) // (a MIDI file has no ramps: their steps)
        conductor.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / change.bpm)),
                            std::round (change.beat * quarters * ticksPerQuarterNote));
    for (const auto& marker : markers::listOf (edit)) // marker meta events (arranging step 3)
        conductor.addEvent (juce::MidiMessage::textMetaEvent (6, marker.name), std::round (marker.beat * quarters * ticksPerQuarterNote));

    int channel = 1;
    int written = 0;
    std::vector<juce::MidiMessageSequence> parts;

    for (auto* track : te::getAudioTracks (edit))
    {
        const auto kind = instruments::kindOf (*track);
        if ((kind != "instrument" && kind != "vocal") || sends::isBus (*track))
            continue;

        const bool vocal = kind == "vocal";
        // Drums on channel 10, as every General MIDI player expects them.
        const auto plugins = instruments::userPlugins (*track);
        const bool drums = ! plugins.isEmpty() && dynamic_cast<DrumSampler*> (plugins.getFirst()) != nullptr;
        const auto thisChannel = drums ? 10 : channel;
        juce::MidiMessageSequence events;
        int notes = 0;

        for (auto* clip : track->getClips())
        {
            auto* midi = dynamic_cast<te::MidiClip*> (clip);
            if (midi == nullptr || midi->isMuted())
                continue;

            const auto visible = midi->getPosition().time;

            // Controller lanes (CCs, pitch bend): the events heard, and for each lane the value in
            // effect where a trimmed clip starts (unless the lane has an event right there). Added
            // before the notes, so at the same moment the controller comes first.
            const auto message = [thisChannel] (const te::MidiControllerEvent& e)
            {
                return e.getType() == te::MidiControllerEvent::pitchWheelType
                         ? juce::MidiMessage::pitchWheel (thisChannel, juce::jlimit (0, 16383, e.getControllerValue()))
                         : juce::MidiMessage::controllerEvent (thisChannel, e.getType(), juce::jlimit (0, 127, e.getControllerValue() >> 7));
            };
            std::map<int, std::pair<double, const te::MidiControllerEvent*>> inEffect; // type -> latest before the start
            std::set<int> atStart;
            juce::MidiMessageSequence heard;
            const auto startTick = ticksAtTime (visible.getStart());
            for (auto* e : midi->getSequenceLooped().getControllerEvents())
            {
                if (controllers::laneOf (e->getType()).isEmpty())
                    continue;

                const auto time = cliploop::loopedEventTime (*e, *midi);
                if (time < visible.getStart())
                {
                    auto& latest = inEffect[e->getType()];
                    if (latest.second == nullptr || time.inSeconds() >= latest.first)
                        latest = { time.inSeconds(), e };
                }
                else if (time < visible.getEnd())
                {
                    const auto tick = ticksAtTime (time);
                    if (tick <= startTick)
                        atStart.insert (e->getType());
                    heard.addEvent (message (*e), tick);
                }
            }
            for (const auto& [type, latest] : inEffect)
                if (atStart.count (type) == 0)
                    events.addEvent (message (*latest.second), startTick);
            events.addSequence (heard, 0);

            for (auto* note : midi->getSequenceLooped().getNotes())
            {
                if (note->isMute())
                    continue;

                const auto range = cliploop::loopedNoteTime (*note, *midi).getIntersectionWith (visible);
                if (range.getLength().inSeconds() < 0.005)
                    continue;

                const auto on = ticksAtTime (range.getStart());
                const auto off = juce::jmax (on + 1, ticksAtTime (range.getEnd()));

                if (vocal)
                    if (const auto lyric = vocals::lyricOf (*note); lyric.isNotEmpty())
                        events.addEvent (juce::MidiMessage::textMetaEvent (5, lyric), on);   // UTF-8

                events.addEvent (juce::MidiMessage::noteOn (thisChannel, note->getNoteNumber(), (juce::uint8) juce::jlimit (1, 127, note->getVelocity())), on);
                events.addEvent (juce::MidiMessage::noteOff (thisChannel, note->getNoteNumber()), off);
                ++notes;
            }

        }

        if (notes == 0)
            continue;

        events.addEvent (juce::MidiMessage::textMetaEvent (3, track->getName()), 0);
        events.sort();
        events.updateMatchedPairs();
        parts.push_back (std::move (events));
        written += notes;

        if (drums)
            continue;

        if (++channel == 10)
            ++channel;
        if (channel > 16)
            channel = 1;
    }

    if (written == 0)
    {
        error = "This song has no notes to export: MIDI files hold the notes of instrument and vocal tracks.";
        return std::nullopt;
    }

    file.addTrack (conductor);
    for (const auto& part : parts)
        file.addTrack (part);
    return file;
}

juce::Result write (te::Edit& edit, const juce::File& target)
{
    juce::String error;
    const auto midi = songToMidi (edit, error);
    if (! midi)
        return juce::Result::fail (error);

    juce::MemoryOutputStream data;
    if (! midi->writeTo (data, 1))
        return juce::Result::fail ("Couldn't write the MIDI file.");

    if (! safewrite::data (target, data.getData(), data.getDataSize()))
        return juce::Result::fail ("Couldn't write " + target.getFullPathName() + ".");

    return juce::Result::ok();
}

} // namespace label::midiexport
