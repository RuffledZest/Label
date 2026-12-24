#include "daw/DemoSong.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/Project.h"
#include "daw/Sends.h"
#include "daw/SongKey.h"
#include "daw/Tempo.h"

namespace label::demosong
{

namespace
{
    namespace te = tracktion::engine;

    constexpr int intro = 0, verse = 4, chorus = 12, outro = 20, bars = 24; // the parts' first bars

    struct Note
    {
        int pitch;
        double beat, length; // from the clip's start, in beats
        int velocity;
    };
    using Notes = std::vector<Note>;

    struct Chord
    {
        int root;                   // the bass's note
        std::array<int, 4> notes;   // low to high
    };

    const Chord am { 33, { 57, 60, 64, 67 } }, f { 29, { 53, 57, 60, 64 } }, c { 36, { 55, 60, 64, 67 } }, g { 31, { 55, 59, 62, 67 } };

    const Chord& chordOf (int bar)
    {
        static const std::array<const Chord*, 4> calm { &am, &f, &c, &g };
        static const std::array<const Chord*, 8> full { &f, &g, &am, &c, &f, &g, &c, &c };
        static const std::array<const Chord*, 4> last { &am, &f, &c, &c };
        return bar >= outro ? *last[(size_t) (bar - outro)] : bar >= chorus ? *full[(size_t) (bar - chorus)] : *calm[(size_t) (bar % 4)];
    }

    /** One bar's notes after another's, from bar `from` up to `to`. */
    template <typename Bar>
    Notes barsOf (int from, int to, Bar&& bar)
    {
        Notes all;
        for (int b = from; b < to; ++b)
            for (auto note : bar (b))
            {
                note.beat += (b - from) * 4.0;
                all.push_back (note);
            }
        return all;
    }

    // ---- The parts ---------------------------------------------------------------------------
    Notes brokenChord (int bar)
    {
        const auto& n = chordOf (bar).notes;
        if (bar == bars - 1) // the end: one chord, left to ring
            return { { n[0] - 12, 0, 4, 94 }, { n[0], 0.03, 4, 82 }, { n[1], 0.06, 4, 84 }, { n[2], 0.09, 4, 86 }, { n[3], 0.12, 4, 92 } };

        Notes notes;
        const std::array<int, 8> order { 0, 1, 2, 3, 2, 3, 1, 2 };
        for (int i = 0; i < 8; ++i)
            notes.push_back ({ n[(size_t) order[(size_t) i]], i * 0.5, 0.95, i == 0 ? 108 : i % 2 == 1 ? 84 : 94 });
        return notes;
    }

    Notes playedChord (int bar)
    {
        Notes notes;
        const auto loud = bar >= chorus ? 8 : 0;
        for (const auto pitch : chordOf (bar).notes)
        {
            notes.push_back ({ pitch, 0, 1.3, 72 + loud });
            notes.push_back ({ pitch, 1.5, 1.9, 62 + loud });
            if (bar % 2 == 1)
                notes.push_back ({ pitch, 3.5, 0.45, 56 + loud });
        }
        return notes;
    }

    Notes bassLine (int bar)
    {
        const auto root = chordOf (bar).root;
        if (bar >= outro)
            return { { root, 0, 3.8, 88 } };
        if (bar < chorus)
            return { { root, 0, 1.3, 98 }, { root, 1.5, 0.45, 80 }, { root, 2.5, 1.1, 90 } };
        return { { root, 0, 0.7, 104 }, { root, 1, 0.4, 82 }, { root, 1.5, 0.45, 92 }, { root + 7, 2, 0.45, 86 }, { root, 2.5, 0.7, 98 }, { root + 12, 3.5, 0.4, 84 } };
    }

    Notes beat (int bar)
    {
        constexpr int kick = 36, snare = 38, clap = 39, closed = 42, lowTom = 41, midTom = 45, highTom = 48, open = 46, crash = 49;
        constexpr double late = 0.05; // the off-beats lean back a little
        const auto full = bar >= chorus;

        if (bar == outro)
            return { { kick, 0, 0.2, 100 }, { crash, 0, 0.5, 80 } };

        Notes notes { { kick, 0, 0.2, 116 }, { kick, 2.5 + late, 0.2, 94 }, { snare, 1, 0.2, 104 }, { snare, 3, 0.2, 108 } };
        if (full)
        {
            notes.push_back ({ kick, 1.5 + late, 0.2, 84 });
            notes.push_back ({ clap, 1, 0.2, 70 });
            notes.push_back ({ clap, 3, 0.2, 74 });
        }
        if (bar == chorus || bar == chorus + 4)
            notes.push_back ({ crash, 0, 0.5, 92 });

        const auto fill = bar == chorus - 1 || bar == outro - 1;
        const auto opens = full && bar % 2 == 1 && ! fill;
        for (int i = 0; i < (fill ? 4 : 8); ++i)
            notes.push_back ({ i == 7 && opens ? open : closed, i * 0.5 + (i % 2 == 1 ? late : 0.0), 0.1, i % 2 == 1 ? 56 : full ? 86 : 76 });
        if (fill)
            for (const auto& hit : Notes { { highTom, 2, 0.2, 84 }, { highTom, 2.25, 0.2, 70 }, { midTom, 2.75, 0.2, 90 }, { lowTom, 3.25, 0.2, 98 }, { lowTom, 3.5, 0.2, 104 } })
                notes.push_back (hit);
        return notes;
    }

    /** The verse's small answer to the chords, one bar in two. */
    Notes answer (int bar)
    {
        const auto& n = chordOf (bar).notes;
        if (bar % 2 == 0)
            return { { n[3] + 12, 2.5, 0.4, 72 }, { n[2] + 12, 3, 0.4, 64 }, { n[1] + 12, 3.5, 0.4, 60 } };
        return { { n[2] + 12, 0, 0.9, 74 }, { n[3] + 12, 2, 0.4, 62 }, { n[2] + 12, 2.5, 0.9, 66 } };
    }

    Notes heldChord (int bar)
    {
        Notes notes;
        const auto& n = chordOf (bar).notes;
        for (size_t i = 1; i < n.size(); ++i)
            notes.push_back ({ n[i] + 12, 0, bar == bars - 1 ? 4.0 : 3.95, 74 });
        return notes;
    }

    /** The chorus's tune: eight bars. */
    const Notes& tune()
    {
        static const Notes notes {
            { 69, 0, 1.4, 92 },    { 72, 1.5, 0.45, 86 }, { 74, 2, 0.95, 96 },   { 72, 3, 0.95, 88 },
            { 71, 4, 1.4, 92 },    { 67, 5.5, 0.45, 82 }, { 71, 6, 0.95, 90 },   { 74, 7, 0.95, 94 },
            { 76, 8, 1.95, 102 },  { 74, 10, 0.45, 88 },  { 72, 10.5, 0.45, 84 }, { 69, 11, 0.95, 88 },
            { 72, 12, 0.95, 92 },  { 67, 13, 2.5, 86 },
            { 69, 16, 1.4, 94 },   { 72, 17.5, 0.45, 88 }, { 77, 18, 0.95, 102 }, { 76, 19, 0.95, 96 },
            { 74, 20, 1.4, 94 },   { 71, 21.5, 0.45, 86 }, { 74, 22, 0.95, 94 },  { 79, 23, 0.95, 104 },
            { 76, 24, 2.9, 104 },  { 74, 27, 0.45, 86 },  { 72, 27.5, 0.45, 84 },
            { 72, 28, 3.6, 92 },
        };
        return notes;
    }

    // ---- Putting it in the song -----------------------------------------------------------------
    struct Clip
    {
        const char* name;
        int from, to;
        Notes notes;
    };

    void setMix (te::AudioTrack& track, float db, float pan)
    {
        if (auto* volume = track.getVolumePlugin())
        {
            volume->setVolumeDb (db);
            volume->setPan (pan);
        }
    }

    te::AudioTrack* addTrack (Project& song, const char* name)
    {
        auto& edit = song.getEdit();
        const auto colour = song.nextTrackColour();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        if (track == nullptr)
            return nullptr;
        track->setColour (colour);
        track->setName (name);
        return track.get();
    }

    te::AudioTrack* addPart (Project& song, const char* name, const char* sound, float db, float pan, const std::vector<Clip>& clips)
    {
        auto& edit = song.getEdit();
        auto* track = addTrack (song, name);
        if (track == nullptr)
            return nullptr;

        instruments::setKind (*track, "instrument");
        instruments::appendUserPlugin (*track, instruments::create (edit, sound));
        setMix (*track, db, pan);

        const auto timeOf = [&] (int bar) { return edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (bar * 4.0)); };
        for (const auto& part : clips)
            if (auto clip = track->insertMIDIClip (part.name, { timeOf (part.from), timeOf (part.to) }, nullptr))
                for (const auto& note : part.notes) // none past the clip's end, where it would be cut
                    clip->getSequence().addNote (note.pitch, tracktion::BeatPosition::fromBeats (note.beat),
                                                 tracktion::BeatDuration::fromBeats (std::min (note.length, (part.to - part.from) * 4.0 - note.beat)), note.velocity, 0, nullptr);
        return track;
    }

    void addEffect (te::AudioTrack& track, const char* effect)
    {
        if (auto plugin = effects::create (track.edit, effect))
            instruments::appendUserPlugin (track, plugin);
    }
}

void build (Project& song)
{
    auto& edit = song.getEdit();
    tempo::setBpm (edit, 0, 92.0);
    songkey::setKey (edit, songkey::Key { 9, "Minor" }, nullptr);
    markers::setAll (edit, { { {}, intro * 4.0, "Intro", {} }, { {}, verse * 4.0, "Verse", {} }, { {}, chorus * 4.0, "Chorus", {} }, { {}, outro * 4.0, "Outro", {} } });

    addPart (song, "Drums", "drums", -5.0f, 0.0f, { { "Verse beat", verse, chorus, barsOf (verse, chorus, beat) },
                                                    { "Chorus beat", chorus, outro + 1, barsOf (chorus, outro + 1, beat) } });
    auto* bass = addPart (song, "Bass", "bass", -6.0f, 0.0f, { { "Bass verse", verse, chorus, barsOf (verse, chorus, bassLine) },
                                                              { "Bass chorus", chorus, outro, barsOf (chorus, outro, bassLine) },
                                                              { "Bass end", outro, bars, barsOf (outro, bars, bassLine) } });
    auto* keys = addPart (song, "Electric Piano", "electric-piano", -6.0f, -0.15f, { { "Intro", intro, verse, barsOf (intro, verse, brokenChord) },
                                                                                    { "Chords", verse, outro, barsOf (verse, outro, playedChord) },
                                                                                    { "Ending", outro, bars, barsOf (outro, bars, brokenChord) } });
    auto* pluck = addPart (song, "Pluck", "pluck", -10.0f, 0.35f, { { "Answers", verse, chorus, barsOf (verse, chorus, answer) } });
    auto* strings = addPart (song, "Strings", "strings", -12.0f, 0.1f, { { "Strings", chorus, bars, barsOf (chorus, bars, heldChord) } });
    auto* lead = addPart (song, "Lead", "soft-lead", -5.0f, 0.0f, { { "Tune", chorus, outro, tune() } });

    if (bass != nullptr)
        addEffect (*bass, "compressor");

    // One reverb they share.
    if (const auto number = sends::nextFreeBus (edit); number >= 0)
        if (auto* room = addTrack (song, "Reverb"))
        {
            sends::makeBus (*room, number);
            addEffect (*room, "reverb");
            for (const auto& [track, db] : std::vector<std::pair<te::AudioTrack*, float>> { { keys, -16.0f }, { pluck, -12.0f }, { strings, -14.0f }, { lead, -10.0f } })
                if (track != nullptr)
                    sends::addSend (*track, number, db);
        }
}

} // namespace label::demosong
