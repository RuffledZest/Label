#include "daw/MidiInput.h"
#include "daw/Instruments.h"
#include "daw/Sends.h"

// Asked for each key on the MIDI thread (patches/tracktion_engine/0011).
namespace tracktion { inline namespace engine { extern std::atomic<float (*) (float)> physicalKeyVelocity; } }

// Whether MIDI output ports are opened (patches/tracktion_engine/0015).
namespace tracktion { inline namespace engine { extern bool opensMidiOutputs; } }

namespace label::midiinput
{

namespace
{
    // The touch in use, as the MIDI thread reads it: the power its velocities are raised to, or
    // (above 0) the one velocity every note has.
    std::atomic<float> touchPower { 1.0f }, touchFixed { 0.0f };

    float shape (float velocity, float power, float fixed)
    {
        if (velocity <= 0)
            return velocity; // a note off
        return juce::jlimit (1.0f / 127.0f, 1.0f, fixed > 0 ? fixed : std::pow (velocity, power));
    }

    float powerOf (const Touch& t)    { return t.curve == "light" ? 0.6f : t.curve == "heavy" ? 1.6f : 1.0f; }
    float fixedOf (const Touch& t)    { return t.curve == "fixed" ? (float) t.fixed / 127.0f : 0.0f; }

    constexpr const char* mergedId = "all_midi_in"; // Tracktion's "All MIDI Ins"

    te::MidiInputDevice* merged (te::Engine& engine)
    {
        for (auto& d : engine.getDeviceManager().getMidiInDevices())
            if (d != nullptr && d->getDeviceID() == mergedId)
                return d.get();
        return nullptr;
    }

    te::InputDeviceInstance* mergedInstance (te::Edit& edit)
    {
        for (auto* instance : edit.getAllInputDevices())
            if (instance->getInputDevice().getDeviceID() == mergedId)
                return instance;
        return nullptr;
    }
}

void prepare (te::Engine& engine)
{
    te::opensMidiOutputs = false; // Label sends no MIDI: other programs can have the outputs

    auto* device = merged (engine);

    // Tracktion builds its MIDI device list on a rescan, which Label's start doesn't get (the
    // list stays empty until one): ask for it. It arrives a moment later, on the message thread.
    if (device == nullptr)
    {
        engine.getDeviceManager().rescanMidiDeviceList();
        return;
    }

    if (! device->isEnabled())
        device->setEnabled (true);

    // Heard while armed (Tracktion's "automatic"), as audio inputs are.
    if (device->getMonitorMode() != te::InputDevice::MonitorMode::automatic)
        device->setMonitorMode (te::InputDevice::MonitorMode::automatic);
}

juce::StringArray deviceNames (te::Engine& engine)
{
    juce::StringArray names;
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (d != nullptr && d->getDeviceType() == te::InputDevice::physicalMidiDevice && d->isEnabled())
            names.add (d->getName());
    return names;
}

bool isWaiting (te::InputDevice& device)
{
    auto* keyboard = dynamic_cast<te::PhysicalMidiInputDevice*> (&device);
    return keyboard != nullptr && keyboard->isEnabled() && ! keyboard->isOpen();
}

PortWatch::News PortWatch::retry (te::Engine& engine)
{
    std::map<juce::String, juce::String> waiting;
    juce::StringArray usable;

    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (auto* keyboard = dynamic_cast<te::PhysicalMidiInputDevice*> (d.get()); keyboard != nullptr && keyboard->isEnabled())
        {
            if (! keyboard->isOpen())
                keyboard->openDevice();

            if (keyboard->isOpen())
                usable.add (keyboard->getDeviceID());
            else
                waiting[keyboard->getDeviceID()] = keyboard->getName();
        }

    return update (waiting, usable);
}

PortWatch::News PortWatch::update (const std::map<juce::String, juce::String>& waiting, const juce::StringArray& usable)
{
    News news;

    for (const auto& [id, name] : waiting)
        if (known.count (id) == 0)
            news.taken.add (name);

    for (const auto& [id, name] : known)
        if (usable.contains (id))
            news.ready.add (name);

    known = waiting;
    return news;
}

bool takesMidi (te::AudioTrack& track)
{
    // Vocal tracks play a stand-in tone for live notes (vocal/core/LiveTone.h).
    const auto kind = instruments::kindOf (track);
    return (kind == "instrument" || kind == "vocal") && ! sends::isBus (track);
}

std::vector<uint32_t> liveSources (te::Engine& engine)
{
    std::vector<uint32_t> sources;
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (d != nullptr)
            sources.push_back (d->getMPESourceID());
    return sources;
}

bool isArmed (te::AudioTrack& track)
{
    auto* instance = mergedInstance (track.edit);
    return instance != nullptr && instance->getTargets().contains (track.itemID) && instance->isRecordingEnabled (track.itemID);
}

bool setArmed (te::AudioTrack& track, bool armed)
{
    if (! takesMidi (track))
        return ! armed;

    prepare (track.edit.engine);

    // The edit makes an instance for a device once it's enabled.
    if (mergedInstance (track.edit) == nullptr)
    {
        track.edit.engine.getDeviceManager().dispatchPendingUpdates();
        track.edit.dispatchPendingUpdatesSynchronously();
    }

    auto* instance = mergedInstance (track.edit);
    if (instance == nullptr)
        return ! armed;

    if (! armed)
    {
        if (instance->getTargets().contains (track.itemID))
            (void) instance->removeTarget (track.itemID, nullptr);   // arming isn't an undoable edit
        return true;
    }

    // Many tracks at once: moveToTrack false keeps the others connected.
    if (! instance->getTargets().contains (track.itemID))
        if (! instance->setTarget (track.itemID, false, nullptr).has_value())
            return false;

    instance->setRecordingEnabled (track.itemID, true);
    return true;
}

void playNote (te::Engine& engine, int note, float velocity)
{
    auto* device = merged (engine);
    if (device == nullptr || note < 0 || note > 127)
        return;

    if (velocity > 0)
        device->keyboardState.noteOn (1, note, juce::jlimit (0.01f, 1.0f, velocity));
    else
        device->keyboardState.noteOff (1, note, 0.0f);
}

void sendController (te::Engine& engine, int controller, int value)
{
    if (auto* device = merged (engine); device != nullptr && controller >= 0 && controller < 128)
        device->handleIncomingMidiMessage (juce::MidiMessage::controllerEvent (1, controller, juce::jlimit (0, 127, value)),
                                           device->getMPESourceID());
}

void panic (te::Engine& engine, te::Edit& edit)
{
    releaseAll (engine);
    sendController (engine, 64, 0);    // sustain off
    sendController (engine, 123, 0);   // all notes off, through the live path (vocal tracks' tone too)

    // And straight to every track's instrument, on every channel, whether it plays MIDI now or not.
    static const auto source = te::createUniqueMPESourceID();
    for (auto* track : te::getAudioTracks (edit))
        for (int channel = 1; channel <= 16; ++channel)
        {
            track->injectLiveMidiMessage (juce::MidiMessage::controllerEvent (channel, 64, 0), source);
            track->injectLiveMidiMessage (juce::MidiMessage::allNotesOff (channel), source);
        }
}

te::LevelMeasurer* activityMeter (te::Engine& engine)
{
    auto* device = merged (engine);
    if (device == nullptr)
        return nullptr;

    device->levelMeasurer.setShowMidi (true);   // it keeps no MIDI levels otherwise
    return &device->levelMeasurer;
}

void releaseAll (te::Engine& engine)
{
    if (auto* device = merged (engine))
        device->keyboardState.allNotesOff (1);
}

void setRecordingMode (te::Engine& engine, const juce::String& mode)
{
    if (auto* device = merged (engine))
    {
        // Tracktion's two switches (MidiInputDevice::addMidiAsTransaction): merge into an
        // overlapping clip, or delete the recorded range before adding the new clip. Both off make
        // a loop's passes takes inside one clip (and a single pass a clip of its own over what was
        // there), which the session turns into Label's takes (daw/MidiTakes).
        device->replaceExistingClips = mode == "replace";
        device->mergeRecordings = mode != "replace" && mode != "takes";
    }
}

Touch checked (Touch t)
{
    if (t.curve != "light" && t.curve != "heavy" && t.curve != "fixed")
        t.curve = "played";
    t.fixed = juce::jlimit (1, 127, t.fixed);
    return t;
}

float touched (float velocity, const Touch& t)
{
    const auto use = checked (t);
    return shape (velocity, powerOf (use), fixedOf (use));
}

void setTouch (const Touch& t)
{
    const auto use = checked (t);
    touchPower = powerOf (use);
    touchFixed = fixedOf (use);

    if (use.curve == "played")
        te::physicalKeyVelocity = nullptr;
    else
        te::physicalKeyVelocity = +[] (float v) { return shape (v, touchPower.load(), touchFixed.load()); };
}

const std::vector<Grid>& grids()
{
    // Tracktion counts in fractions of a beat: a sixteenth note is "1/4 beat" (in 4/4).
    static const std::vector<Grid> all {
        { "off", "(none)", 0.0 },
        { "1/4", "1 beat", 1.0 },
        { "1/8", "1/2 beat", 0.5 },
        { "1/8t", "1/3 beat", 1.0 / 3.0 },
        { "1/16", "1/4 beat", 0.25 },
        { "1/32", "1/8 beat", 0.125 },
    };
    return all;
}

Grid gridFor (const juce::String& name)
{
    for (const auto& g : grids())
        if (name == g.name)
            return g;
    return grids().front();
}

void setQuantise (te::Engine& engine, const juce::String& name)
{
    if (auto* device = merged (engine))
        device->quantisation.setType (gridFor (name).tracktion);
}

double snap (double beats, const Grid& grid)
{
    return grid.beats > 0 ? std::round (beats / grid.beats) * grid.beats : beats;
}

juce::String recordingMode (te::Engine& engine)
{
    auto* device = merged (engine);
    if (device == nullptr || device->mergeRecordings)
        return "merge";
    return device->replaceExistingClips ? "replace" : "takes";
}

} // namespace label::midiinput
