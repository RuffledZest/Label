// Bounce in place (engine/daw/Bounce, Exporter's one-track render; mixing step 8): the file is
// the track's sound before its fader (trim and effects in, fader, pan and folder fader out); the
// new track keeps the fader, pan and sends, so the mix sounds the same; undo takes it all back.
#include "TestHelpers.h"
#include "daw/Bounce.h"
#include "daw/Channel.h"
#include "daw/Exporter.h"
#include "daw/Folders.h"
#include "daw/Project.h"
#include "daw/Sends.h"
#include "daw/TrackOrder.h"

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

    float peakOf (const juce::File& file)
    {
        const auto audio = readAudio (file);
        return audio.getMagnitude (0, audio.getNumSamples());
    }
}

TEST_CASE ("bounce in place: the sound before the fader, on a new track that mixes the same; one undo step")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    juce::StringArray errors;
    // A 0.25 sine starting at 1 s, on a track in a folder at -12 dB, with +6 dB of input trim and its
    // own fader at -6 dB, sending to a bus.
    const auto imported = song->importAudio ({ writeSine (temp.dir.getChildFile ("Sine.wav"), 1.0, 220.0, 0.25f) }, nullptr, {}, errors);
    REQUIRE (imported.size() == 1);
    auto* clip = imported[0];
    auto* track = dynamic_cast<te::AudioTrack*> (clip->getClipTrack());
    REQUIRE (track != nullptr);
    track->setName ("Synth");
    clip->setStart (tracktion::TimePosition::fromSeconds (1.0), false, true);
    REQUIRE (channel::ensureInput (*track, 6.0f) != nullptr);
    track->getVolumePlugin()->setVolumeDb (-6.0f);
    track->getVolumePlugin()->setPan (-0.5f);
    auto* folder = folders::create (edit, "Folder", juce::Colours::orange, te::TrackInsertPoint (*track, true));
    REQUIRE (folder != nullptr);
    trackorder::move (edit, *track, nullptr, folder);
    folders::volumeOf (*folder)->setVolumeDb (-12.0f);
    auto bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    sends::makeBus (*bus, 0);
    REQUIRE (sends::addSend (*track, 0, -3.0f) != nullptr);
    CHECK (bounce::problemWith (*track).isEmpty());
    CHECK (bounce::problemWith (*bus).isNotEmpty());

    Exporter::Settings mix;
    mix.bitDepth = 32;
    const auto before = peakOf (renderWith (edit, mix, temp.dir.getChildFile ("before.wav")));

    // The bounce: 1 s to 2 s plus a 2 s tail, at the sine's level +6 dB (the trim), not -6 or -12.
    const auto range = bounce::rangeOf (*track);
    CHECK (range.getStart() == doctest::Approx (1.0));
    CHECK (range.getEnd() == doctest::Approx (2.0));
    Exporter::Settings one;
    one.bitDepth = 32;
    one.tailSeconds = 0.0;
    one.range = range;
    one.track = track->itemID;
    const auto file = renderWith (edit, one, temp.dir.getChildFile ("Synth Bounce.wav"));
    const auto bounced = readAudio (file);
    // The clips' second, and a tail that stops once it falls silent (at most Tracktion's allowance).
    CHECK (bounced.getNumSamples() >= 48000);
    CHECK (bounced.getNumSamples() <= 48000 * 12);
    CHECK (juce::Decibels::gainToDecibels (bounced.getMagnitude (0, bounced.getNumSamples()) / 0.25f) == doctest::Approx (6.0).epsilon (0.05));
    // The faders it bypassed are back.
    CHECK (track->getVolumePlugin()->isEnabled());
    CHECK (folders::volumeOf (*folder)->isEnabled());

    const auto tracksBefore = te::getAudioTracks (edit).size();
    um.beginNewTransaction();
    auto* added = bounce::addTrack (*track, file, range.getStart(), &um);
    REQUIRE (added != nullptr);
    CHECK (added->getName() == "Synth Bounce");
    CHECK (folders::folderOf (*added) == folder);
    CHECK (track->isMuted (false));
    CHECK (added->getVolumePlugin()->getVolumeDb() == doctest::Approx (-6.0f).epsilon (0.01));
    CHECK (added->getVolumePlugin()->getPan() == doctest::Approx (-0.5f));
    REQUIRE (sends::findSend (*added, 0) != nullptr);
    CHECK (sends::findSend (*added, 0)->getGainDb() == doctest::Approx (-3.0f).epsilon (0.01));
    REQUIRE (added->getClips().size() == 1);
    CHECK (added->getClips()[0]->getPosition().getStart().inSeconds() == doctest::Approx (1.0));

    // The mix sounds the same (the same peak, through the same fader, pan and folder).
    const auto after = peakOf (renderWith (edit, mix, temp.dir.getChildFile ("after.wav")));
    MESSAGE ("mix peak before " << before << ", after the bounce " << after);
    CHECK (before > 0.01f);
    CHECK (juce::Decibels::gainToDecibels (after / before) == doctest::Approx (0.0).epsilon (0.05));

    // Undo: the new track goes, the old one plays again.
    um.undo();
    CHECK (te::getAudioTracks (edit).size() == tracksBefore);
    CHECK_FALSE (track->isMuted (false));

    // A soloed track's solo moves to its bounce (else the song would go silent); undo puts it back.
    track->setSolo (true);
    um.beginNewTransaction();
    auto* soloed = bounce::addTrack (*track, file, range.getStart(), &um);
    REQUIRE (soloed != nullptr);
    CHECK (soloed->isSolo (false));
    CHECK_FALSE (track->isSolo (false));
    CHECK (track->isMuted (false));
    um.undo();
    CHECK (track->isSolo (false));
    CHECK_FALSE (track->isMuted (false));
}
