#pragma once

#include "daw/Exporter.h"
#include "daw/Project.h"

#include <atomic>
#include <future>
#include <set>

/** Kept sound: a track with third-party plugins goes on playing when one of them is gone.

    Plain terms: once a song is saved and Label has a quiet moment, it renders each audio or
    instrument track that uses VST3, CLAP or Audio Unit plugins, before the track's fader, into the
    song's kept/ folder. When the song opens on a computer without one of those plugins, the track
    plays that file in place of its clips and effects (as a frozen track does: daw/Freeze), so it
    sounds as it did. Unfreezing it plays it live, without the plugin.

    The render is made from a copy of the saved song that holds only that track (aloneSong), never
    from the song that is open: playback, a connected keyboard and unsaved edits aren't touched.

    The same file spares the computer: a track whose plugins need a lot of time rests (rest) while
    nobody works on it. It plays its kept sound, and the first edit, a note played on it or an export
    has it play live again (Session::wake). Only where two renders of it were equally loud (steady):
    a plugin that plays differently each time stays live.

    kept/kept.json says which file is which track: { tracks: [{ name, of, file, start, steady }] }, where
    "of" is a fingerprint of everything that shapes the track's sound (fingerprint). project.json
    knows nothing of it: a track playing its kept sound is saved as the live track it stands in for,
    so the song is the same as before where the plugin is there. */
namespace label::keptsound
{

namespace te = tracktion::engine;

/** The song's folder of kept sounds: kept/ in its bundle. */
juce::File folderIn (const juce::File& bundle);

/** Whether a track of project.json's content gets its sound kept: an audio or instrument track with
    clips and a third-party plugin that is on. Not yet one keyed by another track (a sidechain) or
    frozen (its freeze file plays without its plugins anyway). */
bool isWanted (const juce::var& track);

/** The same for a track of the open song (a bus or a vocal track isn't one). */
bool canBeKept (te::AudioTrack&);

/** What shapes the track's sound before its fader, as a short text: the same for the same sound.
    Its name, colour, fader, pan, mute, solo, sends and where it plays into don't count. */
juce::String fingerprint (const juce::var& song, const juce::var& track);

/** The song with only this track, unmuted, playing straight out. */
juce::var aloneSong (const juce::var& song, const juce::var& track);

struct Kept
{
    juce::File file;
    double start = 0;   // seconds into the song
    bool current = true; // false: the track was changed after its sound was kept
    bool steady = false; // rendered twice, it was equally loud throughout
    bool compared = false; // it was rendered twice: steady is known
};

/** The kept sound for a track of this song, or none. */
std::optional<Kept> find (const juce::File& bundle, const juce::var& song, const juce::var& track);

/** Has the track play its kept sound in place of its clips and plugins. Not in the undo history. */
void standIn (te::AudioTrack&, const Kept&);

/** Whether the track plays its kept sound (and isn't one the user froze). */
bool isStandingIn (const te::AudioTrack&);

/** Has the track rest: as standIn, but to save work, with its plugins there. Not in the undo history. */
void rest (te::AudioTrack&, const Kept&);
bool isResting (const te::AudioTrack&);
/** Whether a kept sound is silent from one place in the song to another (seconds): there a track can go to
    rest while it plays, unheard. False if it can't be read. */
bool isSilent (const Kept&, double from, double to);

/** Has a resting track play live again. Not in the undo history. */
void wake (te::AudioTrack&);

/** Whether two renders of a track are as loud as each other throughout: within 1 dB in every three
    seconds that aren't close to silent. False if one can't be read, or once cancelled. Any thread. */
bool soundTheSame (const juce::File&, const juce::File&, const std::atomic<bool>& cancelled);

//==============================================================================
/** Renders what isn't kept yet, one track after another, on a background thread. Message thread. */
class Keeper
{
public:
    /** How large a song's kept/ folder may get, and the room the disk must have left. */
    static constexpr juce::int64 mostBytes = 1024LL * 1024 * 1024, roomToLeave = 2LL * 1024 * 1024 * 1024;

    explicit Keeper (te::Engine& e) : engine (e) {}
    ~Keeper()   { stop(); }

    /** Keeps the sound of every track that wants it and whose kept sound isn't current. song is the
        content of project.json in bundle, as it is on the disk. Those at the places in its "tracks"
        that `heavy` names are rendered twice, to know whether they are steady. */
    void start (const juce::File& bundle, const juce::var& song, double sampleRate, const std::set<int>& heavy = {});

    /** Stops at once; a file half made goes. What was kept before stays. */
    void stop();

    bool isBusy() const     { return busy; }

    /** Whether a plugin belongs to the copy being rendered, not to the user's song. */
    bool owns (te::Plugin&) const;
    bool owns (const juce::AudioPluginInstance&) const;

private:
    void next();
    /** Deletes the sounds no track has any more, once every track has its own. */
    void tidy();
    void finished (juce::Result, const juce::File&);
    void compared (bool same);

    /** A track to render: to keep, or (again) to compare with what is kept. */
    struct Job { juce::var track; bool again = false; };

    te::Engine& engine;
    juce::File bundle;
    juce::var song;
    double sampleRate = 48000.0;
    std::vector<Job> waiting;
    Job current;
    std::unique_ptr<Project> copy;
    juce::File rendering;
    double startSeconds = 0;
    bool busy = false;
    std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>> (false);
    std::future<void> comparing;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    Exporter exporter; // last: stops before the copy it renders goes
};

} // namespace label::keptsound
