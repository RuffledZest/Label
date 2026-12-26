// Freeze (engine/daw/Freeze, Tracktion patch 0005; mixing step 8): a frozen track plays the file of
// its sound before the fader in place of its clips, input stage and effects, so the mix sounds the
// same, effect tails included, and its frozen effects no longer play. Unfreezing and undo bring
// the live track back; the freeze is saved with the song and follows it through Save As.
#include "TestHelpers.h"
#include "daw/Bounce.h"
#include "daw/Channel.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Freeze.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/Sends.h"
#include "daw/Sidechain.h"
#include "daw/Templates.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::File renderWith (te::Edit& edit, Exporter::Settings settings, const juce::File& out)
    {
        Exporter exporter;
        bool done = false;
        juce::File written;
        exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File f)
        {
            CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
            written = f;
            done = true;
        });
        REQUIRE (waitFor ([&] { return done; }, 60000));
        return written;
    }

    /** The whole song, as an export makes it (32-bit, so nothing is lost to dither). */
    juce::AudioBuffer<float> mixOf (te::Edit& edit, const juce::File& out)
    {
        Exporter::Settings mix;
        mix.bitDepth = 32;
        return readAudio (renderWith (edit, mix, out));
    }

    /** What Session's track.freeze does: the track's one-track render into the song's freeze
        folder, then freeze::freeze in one undo step. */
    juce::File freezeTrack (Project& song, te::AudioTrack& track)
    {
        auto& edit = song.getEdit();
        const auto range = bounce::rangeOf (track);
        Exporter::Settings one;
        one.bitDepth = 32;
        one.tailSeconds = 0.0;
        one.range = range;
        one.track = track.itemID;
        auto folder = freeze::folderIn (song.getBundle());
        folder.createDirectory();
        const auto file = renderWith (edit, one, folder.getNonexistentChildFile (track.getName() + " Freeze", ".wav", false));

        edit.getUndoManager().beginNewTransaction ("Freeze");
        freeze::freeze (track, file, range.getStart(), &edit.getUndoManager());
        return file;
    }

    /** Waits until this file can be deleted, and leaves it as it was. Tracktion keeps one it played
        mapped into memory for a few seconds, and until then Windows 10 (and Server 2022) lets it be
        renamed but not deleted. Windows 11 deletes it at once. */
    bool letGo (const juce::File& file)
    {
        const auto copy = file.getSiblingFile ("copy of " + file.getFileName());
        return file.copyFileTo (copy)
            && waitFor ([&] { return file.deleteFile(); }, 15000)
            && copy.moveFileTo (file);
    }

    /** The largest difference between two renders over the longer one (the shorter counts as
        silence past its end), and where it is. */
    std::pair<float, int> differenceOf (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        float largest = 0.0f;
        int at = -1;
        const auto length = std::max (a.getNumSamples(), b.getNumSamples());

        for (int ch = 0; ch < std::min (a.getNumChannels(), b.getNumChannels()); ++ch)
        {
            for (int i = 0; i < length; ++i)
            {
                const auto x = i < a.getNumSamples() ? a.getSample (ch, i) : 0.0f;
                const auto y = i < b.getNumSamples() ? b.getSample (ch, i) : 0.0f;

                if (std::abs (x - y) > largest)
                {
                    largest = std::abs (x - y);
                    at = i;
                }
            }
        }

        return { largest, at };
    }

    void checkSame (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, const char* what)
    {
        const auto [largest, at] = differenceOf (a, b);
        INFO (what << ": largest difference " << largest << " at sample " << at << " (lengths " << a.getNumSamples() << ", " << b.getNumSamples() << ")");
        // The same to -70 dB: the freeze render ends a tail once it falls silent (as a bounce
        // does), so a live reverb's last, inaudible part isn't in the file.
        CHECK (largest < juce::Decibels::decibelsToGain (-70.0f));
    }

    /** A song with a 0.25 sine from 1 s to 2 s on a track with +6 dB of input trim and a reverb
        (its tail rings past the clip), the fader at -6 dB. */
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::AudioTrack* track = nullptr;
        te::Plugin* reverb = nullptr;

        Song()
        {
            juce::StringArray errors;
            const auto imported = song->importAudio ({ writeSine (temp.dir.getChildFile ("Sine.wav"), 1.0, 220.0, 0.25f) }, nullptr, {}, errors);
            REQUIRE (imported.size() == 1);
            imported[0]->setStart (tracktion::TimePosition::fromSeconds (1.0), false, true);
            track = dynamic_cast<te::AudioTrack*> (imported[0]->getClipTrack());
            REQUIRE (track != nullptr);
            track->setName ("Synth");
            REQUIRE (channel::ensureInput (*track, 6.0f) != nullptr);
            auto plugin = effects::create (song->getEdit(), "reverb");
            REQUIRE (plugin != nullptr);
            instruments::appendUserPlugin (*track, plugin);
            reverb = plugin.get();
            track->getVolumePlugin()->setVolumeDb (-6.0f);

            // The reverb's first render ramps its settings in from their defaults, so it differs
            // from later ones at the clip's start: render once before anything is compared.
            mixOf (song->getEdit(), temp.dir.getChildFile ("warm-up.wav"));
        }

        /** Bypass outside the undo history: Tracktion starts a new undo step on a timer, so a
            bypass between renders would be its own step and get in the way of the undo checks. */
        void bypassReverb (bool bypass)
        {
            reverb->state.setProperty (te::IDs::enabled, ! bypass, nullptr);
        }
    };
}

TEST_CASE ("freeze: the track plays its file in place of its effects, tail included; unfreeze and undo")
{
    Song s;
    auto& edit = s.song->getEdit();
    auto& um = edit.getUndoManager();
    CHECK (freeze::problemWith (*s.track).isEmpty());

    const auto live = mixOf (edit, s.temp.dir.getChildFile ("live.wav"));
    REQUIRE (live.getMagnitude (0, live.getNumSamples()) > 0.1f);

    // Frozen: the reverb and trim are frozen into the file (the fader, pan and meter aren't).
    const auto file = freezeTrack (*s.song, *s.track);
    REQUIRE (file.existsAsFile());
    CHECK (file.isAChildOf (s.song->getBundle()));
    CHECK (freeze::isFrozen (*s.track));
    CHECK (freeze::isFrozen (*s.reverb));
    CHECK (freeze::isFrozen (*channel::inputOf (*s.track)));
    CHECK_FALSE (freeze::isFrozen (*s.track->getVolumePlugin()));
    CHECK (freeze::startOf (*s.track) == doctest::Approx (1.0));
    CHECK (freeze::problemWith (*s.track).isNotEmpty()); // frozen already

    // The mix sounds the same, the reverb's tail included (the file plays past the clip's end).
    checkSame (live, mixOf (edit, s.temp.dir.getChildFile ("frozen.wav")), "frozen against live");

    // The frozen effects don't play: bypassing the reverb changes nothing while frozen.
    s.bypassReverb (true);
    checkSame (live, mixOf (edit, s.temp.dir.getChildFile ("frozen-bypassed.wav")), "frozen with the reverb bypassed");
    s.bypassReverb (false);

    // Unfreezing plays the track live again, in one undo step that undo reverses.
    um.beginNewTransaction ("Unfreeze");
    freeze::unfreeze (*s.track, &um);
    CHECK_FALSE (freeze::isFrozen (*s.track));
    CHECK_FALSE (freeze::isFrozen (*s.reverb));
    CHECK (file.existsAsFile()); // kept: undo may freeze it again
    checkSame (live, mixOf (edit, s.temp.dir.getChildFile ("unfrozen.wav")), "unfrozen against live");

    s.bypassReverb (true);
    const auto dry = mixOf (edit, s.temp.dir.getChildFile ("dry.wav"));
    CHECK (differenceOf (live, dry).first > 0.01f); // live again: bypassing the reverb is heard
    s.bypassReverb (false);

    um.undo();
    CHECK (freeze::isFrozen (*s.track));
    CHECK (freeze::isFrozen (*s.reverb));
    checkSame (live, mixOf (edit, s.temp.dir.getChildFile ("refrozen.wav")), "frozen again by undo");

    um.undo(); // the freeze itself
    CHECK_FALSE (freeze::isFrozen (*s.track));
    CHECK_FALSE (freeze::isFrozen (*s.reverb));
    um.redo();
    REQUIRE (freeze::isFrozen (*s.track));

    // Its fader still works while frozen: 6 dB down halves the level. (Last: a fader move is an
    // undo step of its own.)
    s.track->getVolumePlugin()->setVolumeDb (-12.0f);
    const auto quieter = mixOf (edit, s.temp.dir.getChildFile ("quieter.wav"));
    CHECK (quieter.getMagnitude (0, quieter.getNumSamples()) == doctest::Approx (live.getMagnitude (0, live.getNumSamples()) * 0.5f).epsilon (0.02));
    s.track->getVolumePlugin()->setVolumeDb (-6.0f);
}

TEST_CASE ("freeze: a frozen track whose file is gone plays live, its effects included")
{
    Song s;
    auto& edit = s.song->getEdit();
    const auto live = mixOf (edit, s.temp.dir.getChildFile ("live.wav"));

    // Frozen with a file that doesn't exist (as undo may bring back after the file was removed).
    freeze::freeze (*s.track, s.temp.dir.getChildFile ("never written.wav"), 1.0, nullptr);
    REQUIRE (freeze::isFrozen (*s.reverb));
    checkSame (live, mixOf (edit, s.temp.dir.getChildFile ("missing.wav")), "frozen without its file");
}

TEST_CASE ("freeze: saved with the song, kept through Save As; unused freeze files go when it opens")
{
    Song s;
    auto& edit = s.song->getEdit();
    const auto live = mixOf (edit, s.temp.dir.getChildFile ("live.wav"));

    // An unfreeze leaves the first file behind; the second freeze is the one the song plays.
    const auto first = freezeTrack (*s.song, *s.track);
    freeze::unfreeze (*s.track, nullptr);
    const auto second = freezeTrack (*s.song, *s.track);
    REQUIRE (first != second); // a new name each time (Tracktion keeps a file's audio by its path)

    const auto json = s.song->toJson();
    const auto& saved = json["tracks"][0];
    CHECK (saved["freeze"]["file"].toString() == "freeze/" + second.getFileName());
    CHECK ((double) saved["freeze"]["start"] == doctest::Approx (1.0));
    // The plugins' saved states don't carry the freeze mark: "freeze" says what is frozen.
    for (const auto& plugin : *saved["plugins"].getArray())
        CHECK_FALSE (plugin["state"].toString().contains (freeze::pluginMark.toString()));

    // Save As copies the freeze folder and points the track at the copy.
    const auto untitled = s.song->getBundle();
    REQUIRE (letGo (second));
    REQUIRE (s.song->saveAs (s.temp.dir.getChildFile ("Frozen Song")).wasOk());
    const auto bundle = s.song->getBundle();
    CHECK_FALSE (untitled.exists()); // an untitled song moves
    CHECK (freeze::fileOf (*s.track) == freeze::folderIn (bundle).getChildFile (second.getFileName()));
    CHECK (freeze::fileOf (*s.track).existsAsFile());
    checkSame (live, mixOf (edit, s.temp.dir.getChildFile ("saved.wav")), "frozen after Save As");

    // Reopened: frozen, with the same effects frozen, sounding the same. The file the unfreeze
    // left behind is gone (no undo history can bring it back now).
    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), bundle, error, warnings);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());
    auto& e2 = reopened->getEdit();
    auto* track = te::getAudioTracks (e2)[0];
    REQUIRE (freeze::isFrozen (*track));
    CHECK (freeze::fileOf (*track) == freeze::folderIn (bundle).getChildFile (second.getFileName()));
    for (auto* plugin : freeze::pluginsCovered (*track))
        CHECK (freeze::isFrozen (*plugin));
    CHECK_FALSE (freeze::folderIn (bundle).getChildFile (first.getFileName()).exists());
    CHECK (freeze::folderIn (bundle).getChildFile (second.getFileName()).existsAsFile());
    checkSame (live, mixOf (e2, s.temp.dir.getChildFile ("reopened.wav")), "reopened");

    // Without its file the song opens with the track live, and says so.
    reopened.reset();
    const auto played = freeze::folderIn (bundle).getChildFile (second.getFileName());
    REQUIRE (waitFor ([&] { return played.deleteFile(); }, 15000)); // see letGo
    warnings.clear();
    auto withoutFile = Project::open (engine(), bundle, error, warnings);
    REQUIRE (withoutFile != nullptr);
    CHECK (warnings.joinIntoString ("\n").contains ("freeze file is missing"));
    auto* liveTrack = te::getAudioTracks (withoutFile->getEdit())[0];
    CHECK_FALSE (freeze::isFrozen (*liveTrack));
    for (auto* plugin : freeze::pluginsCovered (*liveTrack))
        CHECK_FALSE (freeze::isFrozen (*plugin));
}

TEST_CASE ("freeze: buses and empty tracks can't be frozen")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto empty = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (empty != nullptr);
    CHECK (freeze::problemWith (*empty).contains ("no clips"));

    auto bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    sends::makeBus (*bus, 0);
    CHECK (freeze::problemWith (*bus).contains ("bus"));
}

TEST_CASE ("freeze: a frozen key track still drives a sidechain in a render that mutes it")
{
    // A bass with a hard Compressor keyed by a kick (the second second only). A bounce of the bass
    // renders the kick unheard (muted) for its key: frozen, it must still play into the key.
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    const auto add = [&] (const char* name, double hz, double start, double length)
    {
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        const auto file = writeSine (temp.dir.getChildFile (juce::String (name) + ".wav"), length, hz, 0.5f);
        const auto from = tracktion::TimePosition::fromSeconds (start);
        REQUIRE (track->insertWaveClip (name, file, { { from, from + tracktion::TimeDuration::fromSeconds (length) }, {} }, false) != nullptr);
        track->setName (name);
        return track.get();
    };
    auto* bass = add ("Bass", 110.0, 0.0, 2.0);
    auto* kick = add ("Kick", 2000.0, 1.0, 1.0);
    auto compressor = effects::create (edit, "compressor");
    REQUIRE (compressor != nullptr);
    instruments::appendUserPlugin (*bass, compressor);
    for (auto [id, value] : std::initializer_list<std::pair<const char*, float>> { { "threshold", -40.0f }, { "ratio", 20.0f }, { "attack", 0.3f }, { "release", 10.0f } })
        compressor->getAutomatableParameterByID (id)->setParameter (value, juce::sendNotificationSync);
    REQUIRE (sidechain::setKey (*compressor, kick));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (500); // let Tracktion settle

    const auto bounceBass = [&] (const char* name)
    {
        Exporter::Settings one;
        one.bitDepth = 32;
        one.tailSeconds = 0.0;
        one.range = bounce::rangeOf (*bass);
        one.track = bass->itemID;
        one.sampleRate = 48000.0;
        return readAudio (renderWith (edit, one, temp.dir.getChildFile (name)));
    };

    bounceBass ("warm-up.wav");
    const auto keyedLive = bounceBass ("live key.wav");
    const auto second = keyedLive.getMagnitude (0, 48000, 48000), first = keyedLive.getMagnitude (0, 0, 48000);
    REQUIRE (second < first * 0.5f); // ducked while the kick plays

    freezeTrack (*song, *kick);
    checkSame (keyedLive, bounceBass ("frozen key.wav"), "bounce keyed by a frozen kick");
}

TEST_CASE ("freeze: a track template leaves the freeze out")
{
    Song s;
    freezeTrack (*s.song, *s.track);
    templates::deleteTrack ("Frozen Synth");
    REQUIRE (templates::saveTrack (*s.track, "Frozen Synth", true).wasOk());

    auto other = Project::createUntitled (engine());
    juce::String error;
    auto* added = templates::addTrack (other->getEdit(), "Frozen Synth", error);
    REQUIRE_MESSAGE (added != nullptr, error);
    CHECK_FALSE (freeze::isFrozen (*added));
    for (auto* plugin : added->pluginList)
        CHECK_FALSE (freeze::isFrozen (*plugin));
    templates::deleteTrack ("Frozen Synth");
}

TEST_CASE ("freeze: undo and redo after Save As keep the track on the song's own copy")
{
    Song s;
    auto& um = s.song->getEdit().getUndoManager();
    const auto file = freezeTrack (*s.song, *s.track);
    REQUIRE (s.song->saveAs (s.temp.dir.getChildFile ("Saved")).wasOk());
    const auto copy = freeze::folderIn (s.song->getBundle()).getChildFile (file.getFileName());
    REQUIRE (freeze::fileOf (*s.track) == copy);
    CHECK_FALSE (file.exists()); // the untitled bundle went with Save As

    um.undo(); // unfrozen
    um.redo(); // frozen again, with the path from before Save As
    freeze::adopt (s.song->getEdit(), s.song->getBundle());
    CHECK (freeze::fileOf (*s.track) == copy);
}
