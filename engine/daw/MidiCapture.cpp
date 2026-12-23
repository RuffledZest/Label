#include "daw/MidiCapture.h"
#include <algorithm>
#include <map>

namespace label::midicapture
{

namespace
{
    constexpr const char* mergedId = "all_midi_in"; // Tracktion's "All MIDI Ins" (daw/MidiInput.h)
    constexpr double keepSeconds = 600.0;           // ten minutes of playing
    constexpr size_t keepEvents = 20000;
}

std::vector<Note> latestTake (const std::vector<Event>& events, double playhead, double nowWall)
{
    // The last note played says which stretch of playing is the latest take.
    const auto last = std::find_if (events.rbegin(), events.rend(), [] (const Event& e) { return e.velocity > 0; });
    if (last == events.rend())
        return {};

    const auto pass = last->pass;
    const auto rolling = last->rolling;

    std::vector<Event> take;
    for (const auto& e : events)
        if (e.pass == pass && e.rolling == rolling)
            take.push_back (e);

    double firstWall = 0;
    for (const auto& e : take)
        if (e.velocity > 0) { firstWall = e.wall; break; }

    // Where a note starts in the song: where the song was (rolling), or from the playhead on.
    const auto startOf = [&] (const Event& e) { return rolling ? e.songTime : playhead + (e.wall - firstWall); };

    std::vector<Note> notes;
    std::map<int, std::pair<Event, size_t>> open; // pitch -> its note on, and where it goes

    const auto close = [&] (int pitch, double wall)
    {
        if (auto it = open.find (pitch); it != open.end())
        {
            // Length from the clock, not the song: a note held across a loop's end still lasts.
            notes[it->second.second].length = std::max (0.01, wall - it->second.first.wall);
            open.erase (it);
        }
    };

    for (const auto& e : take)
    {
        if (e.velocity > 0)
        {
            close (e.note, e.wall); // pressed again before it was let go
            open[e.note] = { e, notes.size() };
            notes.push_back ({ e.note, startOf (e), 0.01, e.velocity });
        }
        else
        {
            close (e.note, e.wall);
        }
    }

    // Still held: ends now.
    while (! open.empty())
        close (open.begin()->first, nowWall);

    std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    return notes;
}

//==============================================================================
Recorder::Recorder() = default;

Recorder::~Recorder()
{
    detach();
}

double Recorder::now()
{
    return juce::Time::getMillisecondCounterHiRes() * 0.001;
}

void Recorder::attach (te::Edit& e)
{
    te::InputDeviceInstance* merged = nullptr;
    for (auto* i : e.getAllInputDevices())
        if (i->getInputDevice().getDeviceID() == mergedId)
            merged = i;

    if (&e == edit && merged == instance)
        return;

    detach();
    edit = &e;
    instance = merged;

    if (instance != nullptr)
        instance->addConsumer (this);

    startTimer (50);
}

void Recorder::detach()
{
    stopTimer();

    // The instance may be gone already (its playback context was rebuilt): only a live one is told.
    if (edit != nullptr && instance != nullptr)
        for (auto* i : edit->getAllInputDevices())
            if (i == instance)
                instance->removeConsumer (this);

    instance = nullptr;
    edit = nullptr;
}

std::vector<Event> Recorder::events() const
{
    const juce::ScopedLock sl (lock);
    return kept;
}

void Recorder::clear()
{
    const juce::ScopedLock sl (lock);
    kept.clear();
}

std::vector<Recorder::Controller> Recorder::takeControllers()
{
    const juce::ScopedLock sl (lock);
    return std::exchange (moved, {});
}

void Recorder::add (Event e)
{
    const juce::ScopedLock sl (lock);

    // A start or stop between two notes begins a new take, even if the timer hasn't seen it yet.
    if (e.rolling != lastRolling)
    {
        ++pass;
        lastRolling = e.rolling;
    }

    e.pass = pass;
    kept.push_back (e);

    // Keep the last ten minutes (and never an unbounded list).
    const auto oldest = e.wall - keepSeconds;
    size_t drop = 0;
    while (drop < kept.size() && (kept[drop].wall < oldest || kept.size() - drop > keepEvents))
        ++drop;
    if (drop > 0)
        kept.erase (kept.begin(), kept.begin() + (std::ptrdiff_t) drop);
}

void Recorder::handleIncomingMidiMessage (const juce::MidiMessage& m, te::MPESourceID)
{
    // Called by the instance this listens to, so it is alive here.
    auto* from = instance;

    if (m.isController())
    {
        {
            const juce::ScopedLock sl (lock);
            const auto same = std::find_if (moved.begin(), moved.end(), [&] (const Controller& c) { return c.channel == m.getChannel() && c.number == m.getControllerNumber(); });
            if (same != moved.end())
                same->value = m.getControllerValue();
            else
                moved.push_back ({ m.getChannel(), m.getControllerNumber(), m.getControllerValue() }); // at most 16 x 128
        }

        if (controllerMoved)
            controllerMoved();
        return;
    }

    if (from == nullptr || ! m.isNoteOnOrOff())
        return;

    Event e;
    e.note = m.getNoteNumber();
    e.velocity = m.isNoteOn() ? juce::jlimit (1, 127, (int) m.getVelocity()) : 0;
    e.wall = m.getTimeStamp() > 0 ? m.getTimeStamp() : now();
    e.rolling = from->context.isPlaying();
    e.songTime = e.rolling ? from->context.globalStreamTimeToEditTime (e.wall).inSeconds() : 0.0;
    add (e);
}

void Recorder::timerCallback()
{
    if (edit == nullptr)
        return;

    // A rebuilt playback context makes new input instances: listen to the new one.
    bool alive = false;
    for (auto* i : edit->getAllInputDevices())
        alive = alive || (i == instance && instance != nullptr);
    if (! alive)
    {
        instance = nullptr;
        attach (*edit);
    }

    // Notice starts and stops between notes, so playing after a stop is a new take.
    const auto rolling = edit->getTransport().isPlaying();
    const juce::ScopedLock sl (lock);
    if (rolling != lastRolling)
    {
        ++pass;
        lastRolling = rolling;
    }
}

} // namespace label::midicapture
