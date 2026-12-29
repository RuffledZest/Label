#include "daw/MidiCapture.h"
#include <algorithm>
#include <map>
#include <set>

namespace label::midicapture
{

namespace
{
    constexpr const char* mergedId = "all_midi_in"; // Tracktion's "All MIDI Ins" (daw/MidiInput.h)
    constexpr double keepSeconds = 600.0;           // ten minutes of playing
    constexpr size_t keepEvents = 50000;
    constexpr double controlStep = 0.005;           // a wheel's moves closer than this are one
    constexpr int pedalDown = 64 << 7;

    bool isPedal (int type)     { return type == 64 || type == 66 || type == 67; }
}

namespace
{
    /** The latest stretch of playing. */
    struct Take
    {
        Take (const std::vector<Event>& all, double head) : playhead (head)
        {
            // The last note played says which one that is.
            const auto last = std::find_if (all.rbegin(), all.rend(), [] (const Event& e) { return e.velocity > 0; });
            if (last == all.rend())
                return;

            rolling = last->rolling;
            for (const auto& e : all)
                if (e.pass == last->pass && e.rolling == rolling)
                    events.push_back (e);

            // The song's place tells tries apart while it plays; while stopped, a pause does.
            if (! rolling)
                forgetBefore (lastPause());

            firstWall = std::find_if (events.begin(), events.end(), [] (const Event& e) { return e.velocity > 0; })->wall;
        }

        /** Where a moment of it is in the song: where the song was (rolling), or from the playhead on. */
        double timeOf (const Event& e) const    { return rolling ? e.songTime : playhead + (e.wall - firstWall); }

        /** When the first note after the last long pause was played. */
        double lastPause() const
        {
            std::set<int> held;
            double quietSince = events.front().wall, from = quietSince;
            for (const auto& e : events)
            {
                if (e.controller >= 0)
                    continue;
                if (e.velocity > 0)
                {
                    if (held.empty() && e.wall - quietSince > pauseBetweenTakes)
                        from = e.wall;
                    held.insert (e.note);
                }
                else
                {
                    held.erase (e.note);
                }
                quietSince = e.wall;
            }
            return from;
        }

        /** Drops the notes before it. The pedals and wheels stay: they say where each stood by then. */
        void forgetBefore (double wall)
        {
            events.erase (std::remove_if (events.begin(), events.end(),
                                          [wall] (const Event& e) { return e.controller < 0 && e.wall < wall; }),
                          events.end());
        }

        std::vector<Event> events;
        double playhead = 0, firstWall = 0;
        bool rolling = false;
    };
}

bool isPlayed (int type)
{
    return isPedal (type) || type == 1 || type == 2 || type == 11 || type == te::MidiControllerEvent::pitchWheelType;
}

std::vector<Note> latestTake (const std::vector<Event>& events, double playhead, double nowWall)
{
    const Take take (events, playhead);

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

    for (const auto& e : take.events)
    {
        if (e.controller >= 0)
            continue;
        if (e.velocity > 0)
        {
            close (e.note, e.wall); // pressed again before it was let go
            open[e.note] = { e, notes.size() };
            notes.push_back ({ e.note, take.timeOf (e), 0.01, e.velocity });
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

std::vector<Control> latestControls (const std::vector<Event>& events, double playhead, double nowWall)
{
    const auto notes = latestTake (events, playhead, nowWall);
    if (notes.empty())
        return {};

    const Take take (events, playhead);
    const auto start = notes.front().start;
    double end = 0;
    for (const auto& n : notes)
        end = std::max (end, n.start + n.length);

    std::vector<Control> controls;
    std::map<int, int> now;     // where each one is
    bool playing = false;

    for (const auto& e : take.events)
    {
        if (e.velocity > 0 && ! playing)
        {
            // Where they stood as the first note was played. (0, or the middle for the pitch wheel, is
            // where they rest: nothing to say.)
            playing = true;
            for (const auto& [type, value] : now)
                if (value != (type == te::MidiControllerEvent::pitchWheelType ? 8192 : 0))
                    controls.push_back ({ type, start, value });
        }
        if (e.controller < 0 || ! isPlayed (e.controller))
            continue;

        const auto was = now.count (e.controller) > 0 ? now[e.controller] : 0;
        const auto time = take.timeOf (e);
        const auto comesUp = isPedal (e.controller) && was >= pedalDown && e.value < pedalDown;
        if (playing && (time <= end || comesUp))
            controls.push_back ({ e.controller, time, e.value });
        if (! playing || time <= end || comesUp)
            now[e.controller] = e.value;
    }

    // A pedal left down would hold everything after the clip too.
    for (const auto& [type, value] : now)
        if (isPedal (type) && value >= pedalDown)
            controls.push_back ({ type, end, 0 });

    std::stable_sort (controls.begin(), controls.end(), [] (const Control& a, const Control& b) { return a.time < b.time; });
    return controls;
}

te::MidiClip* putOn (te::AudioTrack& track, const Phrase& phrase, bool replace, juce::UndoManager& um)
{
    if (phrase.notes.empty())
        return nullptr;

    using tracktion::BeatDuration;
    using tracktion::BeatPosition;
    auto& tempo = track.edit.tempoSequence;

    auto first = phrase.notes.front().start, last = 0.0;
    for (const auto& n : phrase.notes)
    {
        first = std::min (first, n.start);
        last = std::max (last, n.start + n.length);
    }
    const tracktion::TimeRange played { tempo.toTime (BeatPosition::fromBeats (first)), tempo.toTime (BeatPosition::fromBeats (last)) };
    for (const auto& c : phrase.controls)
        last = std::max (last, c.beat);

    const auto startBeat = std::floor (first + 1.0e-6);
    const tracktion::TimeRange range { tempo.toTime (BeatPosition::fromBeats (startBeat)),
                                       tempo.toTime (BeatPosition::fromBeats (std::max (startBeat + 1.0, std::ceil (last - 1.0e-6)))) };

    te::MidiClip::Ptr clip;
    if (! replace)
    {
        // The one a recording would go into (te::AudioTrack::mergeInMidiSequence).
        for (auto* c : track.getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (c); midi != nullptr && ! c->isMuted() && ! c->isLooping() && c->getPosition().time.overlaps (played))
            {
                clip = midi;
                break;
            }
        if (clip != nullptr)
        {
            if (clip->getPosition().getStart() > played.getStart())
                clip->extendStart (range.getStart());
            if (clip->getPosition().getEnd() < played.getEnd())
                clip->setEnd (range.getEnd(), true);
        }
    }
    else
    {
        track.deleteRegion (range, nullptr);
    }

    // Named after its track, as a recorded clip is.
    if (clip == nullptr)
        clip = track.insertMIDIClip (track.getName(), range, nullptr);
    if (clip == nullptr)
        return nullptr;

    auto& sequence = clip->getSequence();
    const auto zero = tempo.toBeats (clip->getPosition().getStartOfSource()).inBeats();
    for (const auto& n : phrase.notes)
        sequence.addNote (n.pitch, BeatPosition::fromBeats (std::max (0.0, n.start - zero)), BeatDuration::fromBeats (n.length), n.velocity, 0, &um);
    for (const auto& c : phrase.controls)
        sequence.addControllerEvent (BeatPosition::fromBeats (std::max (0.0, c.beat - zero)), c.type, c.value, &um);
    return clip.get();
}

//==============================================================================
Recorder::Recorder() = default;

Recorder::~Recorder()
{
    detach();
}

namespace
{
    double computersClock()     { return juce::Time::getMillisecondCounterHiRes() * 0.001; }
}

double Recorder::now() const
{
    return computersClock() + ahead.load();
}

double Recorder::heardAt (double stamp)
{
    if (stamp <= 0)
        return now();

    // A message comes in a moment after it was played, so this is a hair less than the real difference.
    ahead = stamp - computersClock();
    return stamp;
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
    return { kept.begin(), kept.end() };
}

void Recorder::clear()
{
    const juce::ScopedLock sl (lock);
    kept.clear();
}

void Recorder::add (Controller c)
{
    {
        const juce::ScopedLock sl (lock);
        const auto same = std::find_if (moved.begin(), moved.end(), [&] (const Controller& o) { return o.channel == c.channel && o.number == c.number; });
        if (same != moved.end())
            same->value = c.value;
        else
            moved.push_back (c); // at most 16 x 128
    }

    if (controllerMoved)
        controllerMoved();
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

    // A wheel sends many moves a second: the latest of those close together is enough.
    if (e.controller >= 0 && ! kept.empty())
        if (auto& latest = kept.back(); latest.controller == e.controller && latest.pass == pass && e.wall - latest.wall < controlStep && ! isPedal (e.controller))
        {
            latest.value = e.value;
            return;
        }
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
        add (Controller { m.getChannel(), m.getControllerNumber(), m.getControllerValue() });

    Event e;
    if (m.isPitchWheel())
    {
        e.controller = te::MidiControllerEvent::pitchWheelType;
        e.value = m.getPitchWheelValue();
    }
    else if (m.isController() && isPlayed (m.getControllerNumber()))
    {
        e.controller = m.getControllerNumber();
        e.value = m.getControllerValue() << 7;
    }
    else if (m.isNoteOnOrOff())
    {
        e.note = m.getNoteNumber();
        e.velocity = m.isNoteOn() ? juce::jlimit (1, 127, (int) m.getVelocity()) : 0;
    }
    else
        return;

    if (from == nullptr)
        return;
    e.wall = heardAt (m.getTimeStamp());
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
