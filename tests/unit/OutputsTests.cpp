// Where a track plays (daw/Outputs): into a bus instead of the master. What is heard, in the mix, in
// stems and bounced; and the bus stays the right one through moves, deletes, undo and saving.
#include "TestHelpers.h"
#include "daw/Bounce.h"
#include "daw/DawProject.h"
#include "daw/DawProjectImport.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Folders.h"
#include "daw/Outputs.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Sends.h"
#include "daw/Sidechain.h"
#include "daw/TrackOrder.h"

using namespace label;
using namespace label::test;

namespace
{
    /** Two tracks playing tones and a bus. */
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> project = Project::createUntitled (engine());
        te::Edit& edit = project->getEdit();
        te::AudioTrack *low = nullptr, *high = nullptr, *bus = nullptr;

        Song()
        {
            juce::StringArray errors;
            REQUIRE (project->importAudio ({ writeSine (temp.dir.getChildFile ("Low.wav"), 1.0, 220.0, 0.25f), writeSine (temp.dir.getChildFile ("High.wav"), 1.0, 1760.0, 0.25f) },
                                           nullptr, {}, errors).size() == 2);
            low = te::getAudioTracks (edit)[0];
            high = te::getAudioTracks (edit)[1];
            bus = addBus ("Drums");
        }

        te::AudioTrack* addBus (const char* name)
        {
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            track->setName (name);
            sends::makeBus (*track, sends::nextFreeBus (edit));
            return track.get();
        }

        std::vector<juce::AudioBuffer<float>> render (Exporter::Settings settings)
        {
            settings.bitDepth = 32;
            const auto out = temp.dir.getNonexistentChildFile ("out", settings.stems ? "" : ".wav");
            Exporter exporter;
            bool done = false;
            exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File)
            {
                CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
                done = true;
            });
            REQUIRE (waitFor ([&] { return done; }, 60000));
            std::vector<juce::AudioBuffer<float>> sounds;
            for (const auto& f : exporter.files())
                sounds.push_back (readAudio (f.file));
            if (sounds.empty())
                sounds.push_back (readAudio (out));
            return sounds;
        }

        /** The mix's level (its peak between the ends). */
        float mix()                                 { return levelOf (render ({}).front()); }

        static float levelOf (const juce::AudioBuffer<float>& audio)
        {
            return audio.getNumSamples() > 0 ? audio.getMagnitude (0, audio.getNumSamples()) : 0.0f;
        }
    };

    te::AudioTrack* playsInto (te::AudioTrack& track)   { return track.getOutput().getDestinationTrack(); }
}

TEST_CASE ("outputs: a track in a bus is heard once, through the bus's fader, mute and solo")
{
    Song s;
    const auto before = s.mix();
    CHECK (outputs::check (*s.low, *s.bus).isEmpty());
    outputs::set (*s.low, s.bus);
    outputs::set (*s.high, s.bus);
    CHECK (outputs::busOf (*s.low) == s.bus);
    CHECK (s.mix() == doctest::Approx (before).epsilon (0.02));

    s.bus->getVolumePlugin()->setVolumeDb (-12.0f);
    CHECK (s.mix() == doctest::Approx (before * juce::Decibels::decibelsToGain (-12.0f)).epsilon (0.03));
    s.bus->getVolumePlugin()->setVolumeDb (0.0f);

    s.bus->setMute (true);
    CHECK (s.mix() < 0.001f);
    s.bus->setMute (false);

    s.bus->setSolo (true);
    CHECK (s.mix() == doctest::Approx (before).epsilon (0.02));
    s.bus->setSolo (false);
    s.low->setSolo (true); // heard through the bus, alone
    CHECK (s.mix() == doctest::Approx (0.25).epsilon (0.03));
    s.low->setSolo (false);

    outputs::set (*s.low, nullptr);
    s.bus->setMute (true);
    CHECK (s.mix() == doctest::Approx (0.25).epsilon (0.03)); // only the one in the master
}

TEST_CASE ("outputs: the bus stays the right one when tracks move, a bus is deleted, and on undo")
{
    Song s;
    auto* other = s.addBus ("Other");
    auto& um = s.edit.getUndoManager();
    um.beginNewTransaction();
    outputs::set (*s.low, s.bus);
    CHECK (playsInto (*s.low) == s.bus);

    // The other bus takes this one's place in the list, which is how Tracktion names it.
    um.beginNewTransaction();
    trackorder::move (s.edit, *other, s.low, nullptr);
    outputs::sync (s.edit);
    CHECK (playsInto (*s.low) == s.bus);
    um.beginNewTransaction();
    trackorder::move (s.edit, *other, nullptr, nullptr);
    outputs::sync (s.edit);
    CHECK (playsInto (*s.low) == s.bus);

    um.beginNewTransaction();
    outputs::forgetBus (s.edit, sends::busNumberOf (*s.bus));
    s.edit.deleteTrack (s.bus);
    outputs::sync (s.edit);
    CHECK (outputs::busOf (*s.low) == nullptr);
    CHECK (playsInto (*s.low) == nullptr);
    CHECK (s.mix() > 0.4f); // back in the master

    REQUIRE (um.undo());
    outputs::sync (s.edit);
    auto* back = outputs::busOf (*s.low);
    REQUIRE (back != nullptr);
    CHECK (back->getName() == "Drums");
    CHECK (playsInto (*s.low) == back);

    REQUIRE (um.undo());
    REQUIRE (um.undo());
    REQUIRE (um.undo());
    outputs::sync (s.edit);
    CHECK (outputs::busOf (*s.low) == nullptr);
    CHECK (playsInto (*s.low) == nullptr);
}

TEST_CASE ("outputs: what is refused, and folders")
{
    Song s;
    auto* other = s.addBus ("Other");
    CHECK (outputs::check (*s.low, *s.high).isNotEmpty());
    CHECK (outputs::check (*s.bus, *s.bus).isNotEmpty());

    // The bus's sound drives a compressor on the track: playing into the bus would be a loop.
    auto plugin = effects::create (s.edit, "compressor");
    REQUIRE (plugin != nullptr);
    s.low->pluginList.insertPlugin (plugin, 0, nullptr);
    REQUIRE (sidechain::setKey (*plugin, s.bus));
    CHECK (outputs::check (*s.low, *s.bus).isNotEmpty());
    CHECK (outputs::check (*s.high, *s.bus).isEmpty());
    // The other way round: a track in the bus can't be keyed from it.
    REQUIRE (sidechain::setKey (*plugin, nullptr));
    outputs::set (*s.low, s.bus);
    CHECK_FALSE (sidechain::keySources (*plugin).contains (s.bus));
    CHECK (sidechain::keySources (*plugin).contains (s.high));

    // In a folder it plays into the folder; out again, into its bus.
    s.bus->getVolumePlugin()->setVolumeDb (-100.0f);
    s.high->setMute (true);
    CHECK (s.mix() < 0.001f);
    auto* folder = folders::create (s.edit, "Folder", juce::Colours::orange, te::TrackInsertPoint (*s.low, true));
    trackorder::move (s.edit, *s.low, nullptr, folder);
    outputs::sync (s.edit);
    CHECK (outputs::busOf (*s.low) == nullptr);
    CHECK_FALSE (sidechain::keySources (*plugin).contains (s.bus)); // it would loop once taken out
    CHECK (outputs::check (*s.low, *other).isNotEmpty());
    CHECK (s.mix() == doctest::Approx (0.25).epsilon (0.03));
    folders::setVca (*folder, true, nullptr);
    outputs::sync (s.edit);
    CHECK (outputs::busOf (*s.low) == s.bus);
    CHECK (s.mix() < 0.001f);
}

TEST_CASE ("outputs: stems add up to the mix, and a bounce is heard")
{
    Song s;
    outputs::set (*s.low, s.bus);
    outputs::set (*s.high, s.bus); // both in it: each stem has its own track only
    s.bus->getVolumePlugin()->setVolumeDb (-6.0f);
    REQUIRE (sends::addSend (*s.high, 0, -6.0f) != nullptr); // to the bus it plays into: part of its own stem
    juce::StringArray errors;
    REQUIRE (s.project->importAudio ({ writeSine (s.temp.dir.getChildFile ("Out.wav"), 1.0, 440.0, 0.1f) }, nullptr, {}, errors).size() == 1);
    auto* outside = te::getAudioTracks (s.edit).getLast();
    REQUIRE (sends::addSend (*outside, 0, -6.0f) != nullptr); // the bus's own stem

    const auto mix = s.render ({}).front();
    Exporter::Settings settings;
    settings.stems = true;
    const auto stems = s.render (settings);
    REQUIRE (stems.size() == 4); // each track, and the bus with what's sent to it
    CHECK (Song::levelOf (stems[0]) == doctest::Approx (0.25f * juce::Decibels::decibelsToGain (-6.0f)).epsilon (0.03));


    auto sum = stems[0];
    for (size_t i = 1; i < stems.size(); ++i)
        for (int ch = 0; ch < sum.getNumChannels(); ++ch)
            sum.addFrom (ch, 0, stems[i], ch, 0, juce::jmin (sum.getNumSamples(), stems[i].getNumSamples()));
    REQUIRE (sum.getNumSamples() == mix.getNumSamples());
    auto worst = 0.0f;
    for (int i = 0; i < mix.getNumSamples(); ++i)
        worst = juce::jmax (worst, std::abs (sum.getSample (0, i) - mix.getSample (0, i)));
    CHECK (worst < 0.001f);

    // The track alone, before its fader and its bus.
    Exporter::Settings bounce;
    bounce.track = s.low->itemID;
    CHECK (Song::levelOf (s.render (bounce).front()) == doctest::Approx (0.25).epsilon (0.03));

    auto* bounced = bounce::addTrack (*s.low, s.temp.dir.getChildFile ("Low.wav"), 0.0, &s.edit.getUndoManager());
    REQUIRE (bounced != nullptr);
    CHECK (outputs::busOf (*bounced) == s.bus);
    CHECK (playsInto (*bounced) == s.bus);
}

TEST_CASE ("outputs: a bus into a bus: both faders count, no circles, and they can be turned round")
{
    Song s;
    auto* all = s.addBus ("All");
    outputs::set (*s.low, s.bus);
    outputs::set (*s.high, all);
    REQUIRE (outputs::check (*s.bus, *all).isEmpty());
    outputs::set (*s.bus, all);
    CHECK (playsInto (*s.bus) == all);
    CHECK (outputs::busesAfter (*s.low) == juce::Array<te::AudioTrack*> ({ s.bus, all }));
    CHECK (outputs::check (*all, *s.bus).isNotEmpty());

    s.high->setMute (true);
    s.bus->getVolumePlugin()->setVolumeDb (-6.0f);
    all->getVolumePlugin()->setVolumeDb (-6.0f);
    CHECK (s.mix() == doctest::Approx (0.25f * juce::Decibels::decibelsToGain (-12.0f)).epsilon (0.03));
    all->setMute (true);
    CHECK (s.mix() < 0.001f);
    CHECK (Exporter::stemTracks (s.edit).isEmpty()); // silent in the mix, so no stem
    all->setMute (false);
    s.low->setSolo (true);
    CHECK (s.mix() == doctest::Approx (0.25f * juce::Decibels::decibelsToGain (-12.0f)).epsilon (0.03));
    s.low->setSolo (false);
    s.high->setMute (false);

    // Stems still add up, with a sender into the inner bus.
    REQUIRE (sends::addSend (*s.high, sends::busNumberOf (*s.bus), -6.0f) != nullptr);
    const auto mix = s.render ({}).front();
    Exporter::Settings settings;
    settings.stems = true;
    const auto stems = s.render (settings);
    REQUIRE (stems.size() == 3);
    auto worst = 0.0f;
    for (int i = 0; i < mix.getNumSamples(); ++i)
    {
        auto sum = 0.0f;
        for (const auto& stem : stems)
            sum += i < stem.getNumSamples() ? stem.getSample (0, i) : 0.0f;
        worst = juce::jmax (worst, std::abs (sum - mix.getSample (0, i)));
    }
    CHECK (worst < 0.001f);

    // The other way round, in one go (an undo does this).
    outputs::setSavedBus (*s.bus, -1, nullptr);
    outputs::setSavedBus (*all, sends::busNumberOf (*s.bus), nullptr);
    outputs::sync (s.edit);
    CHECK (playsInto (*all) == s.bus);
    CHECK (playsInto (*s.bus) == nullptr);
}

TEST_CASE ("outputs: a folder into a bus: its tracks go through both, and a solo inside is heard")
{
    Song s;
    auto* folder = folders::create (s.edit, "Kit", juce::Colours::red, te::TrackInsertPoint::getEndOfTracks (s.edit));
    REQUIRE (folder != nullptr);
    REQUIRE (trackorder::move (s.edit, *s.low, nullptr, folder).isEmpty());
    REQUIRE (outputs::check (*folder, *s.bus).isEmpty());
    outputs::set (*folder, s.bus);
    CHECK (outputs::busOf (*folder) == s.bus);
    CHECK (outputs::busOf (*s.low) == nullptr); // it plays into the folder
    CHECK (outputs::busesAfter (*s.low) == juce::Array<te::AudioTrack*> ({ s.bus }));

    s.high->setMute (true);
    const auto level = 0.25f * juce::Decibels::decibelsToGain (-12.0f);
    folders::volumeOf (*folder)->setVolumeDb (-6.0f);
    s.bus->getVolumePlugin()->setVolumeDb (-6.0f);
    CHECK (s.mix() == doctest::Approx (level).epsilon (0.03));
    s.low->setSolo (true);
    CHECK (s.mix() == doctest::Approx (level).epsilon (0.03));
    s.low->setSolo (false);
    folder->setSolo (true);
    CHECK (s.mix() == doctest::Approx (level).epsilon (0.03));
    folder->setSolo (false);
    s.bus->setSolo (true);
    CHECK (s.mix() == doctest::Approx (level).epsilon (0.03));
    s.bus->setSolo (false);
    s.bus->setMute (true);
    CHECK (s.mix() < 0.001f);
    CHECK (Exporter::stemTracks (s.edit).isEmpty());
    s.bus->setMute (false);
    s.high->setMute (false);

    // Stems add up, one a track and one a folder, with a sender into the bus.
    REQUIRE (sends::addSend (*s.high, sends::busNumberOf (*s.bus), -6.0f) != nullptr);
    const auto mix = s.render ({}).front();
    for (const auto byFolder : { false, true })
    {
        CAPTURE (byFolder);
        Exporter::Settings settings;
        settings.stems = true;
        settings.stemsByFolder = byFolder;
        const auto stems = s.render (settings);
        CHECK (stems.size() == 3);
        auto worst = 0.0f;
        for (int i = 0; i < mix.getNumSamples(); ++i)
        {
            auto sum = 0.0f;
            for (const auto& stem : stems)
                sum += i < stem.getNumSamples() ? stem.getSample (0, i) : 0.0f;
            worst = juce::jmax (worst, std::abs (sum - mix.getSample (0, i)));
        }
        CHECK (worst < 0.001f);
    }

    // A VCA passes no sound: its tracks play where they are set to. Unpacked, they keep the bus.
    folders::setVca (*folder, true, nullptr);
    outputs::sync (s.edit);
    CHECK (outputs::busOf (*folder) == nullptr);
    CHECK (playsInto (*s.low) == nullptr);
    folders::setVca (*folder, false, nullptr);
    folders::unpack (s.edit, *folder);
    outputs::sync (s.edit);
    CHECK (playsInto (*s.low) == s.bus);
}

TEST_CASE ("outputs: a folder and a bus can't make a loop through a sidechain key")
{
    Song s;
    auto* folder = folders::create (s.edit, "Kit", juce::Colours::red, te::TrackInsertPoint::getEndOfTracks (s.edit));
    auto comp = effects::create (s.edit, "compressor");
    REQUIRE (comp != nullptr);
    s.low->pluginList.insertPlugin (comp, 0, nullptr);

    // The bus drives the track's compressor: neither order of the other two steps is let through.
    REQUIRE (sidechain::setKey (*comp, s.bus));
    outputs::set (*folder, s.bus);
    CHECK (trackorder::problemWith (s.edit, *s.low, nullptr, folder).isNotEmpty());
    outputs::set (*folder, nullptr);
    REQUIRE (trackorder::move (s.edit, *s.low, nullptr, folder).isEmpty());
    CHECK (outputs::check (*folder, *s.bus).isNotEmpty());

    // And the key, once the folder plays into the bus.
    REQUIRE (sidechain::setKey (*comp, nullptr));
    REQUIRE (outputs::check (*folder, *s.bus).isEmpty());
    outputs::set (*folder, s.bus);
    CHECK_FALSE (sidechain::keySources (*comp).contains (s.bus));
}

TEST_CASE ("outputs: a song file that sends buses round in a circle opens without one")
{
    Song s;
    auto* all = s.addBus ("All");
    outputs::setSavedBus (*s.bus, sends::busNumberOf (*all), nullptr);
    outputs::setSavedBus (*all, sends::busNumberOf (*s.bus), nullptr);
    CHECK (outputs::busesAfter (*s.bus).size() == 2); // it ends
    const auto saved = format::write (s.edit, s.temp.dir);

    auto opened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (saved, opened->getEdit(), s.temp.dir, warnings).wasOk());
    CHECK (warnings.size() == 1);
    int into = 0;
    for (auto* t : te::getAudioTracks (opened->getEdit()))
        into += playsInto (*t) != nullptr ? 1 : 0;
    CHECK (into == 1);
}

TEST_CASE ("outputs: saved with the song, and carried by DAWproject files")
{
    Song s;
    outputs::set (*s.low, s.bus);
    outputs::set (*s.bus, s.addBus ("All"));
    auto* folder = folders::create (s.edit, "Kit", juce::Colours::red, te::TrackInsertPoint::getEndOfTracks (s.edit));
    REQUIRE (trackorder::move (s.edit, *s.high, nullptr, folder).isEmpty());
    outputs::set (*folder, s.bus);
    trackorder::move (s.edit, *s.bus, s.low, nullptr); // the bus comes first in the file
    const auto saved = format::write (s.edit, s.temp.dir);

    auto opened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (saved, opened->getEdit(), s.temp.dir, warnings).wasOk());
    const auto into = [] (te::Edit& edit, const char* name) -> juce::String
    {
        for (auto* t : te::getAudioTracks (edit))
            if (t->getName() == name)
                if (auto* bus = playsInto (*t))
                    return bus->getName();
        return {};
    };
    CHECK (into (opened->getEdit(), "Low") == "Drums");
    CHECK (into (opened->getEdit(), "High") == "Drums"); // through its folder
    const auto folderOutput = [] (te::Edit& edit) -> juce::String
    {
        for (auto* t : folders::tracksInOrder (edit))
            if (auto* f = dynamic_cast<te::FolderTrack*> (t))
                if (auto* bus = outputs::busOf (*f))
                    return bus->getName();
        return {};
    };
    CHECK (folderOutput (opened->getEdit()) == "Drums");
    CHECK (into (opened->getEdit(), "Drums") == "All");

    juce::String error;
    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    const auto made = dawproject::read (s.edit, error);
    REQUIRE (made.has_value());
    const auto file = s.temp.dir.getChildFile ("Song.dawproject");
    REQUIRE (dawproject::write (*made, file, formats).wasOk());
    auto imported = Project::createUntitled (engine());
    const auto package = dawproject::open (file, imported->getAudioFolder(), imported->getBundle(), formats, error);
    const auto placed = dawproject::place (*imported, package);
    CHECK (placed.warnings.isEmpty());
    CHECK (into (imported->getEdit(), "Low") == "Drums");
    CHECK (into (imported->getEdit(), "High") == "Drums");
    CHECK (folderOutput (imported->getEdit()) == "Drums");
    CHECK (into (imported->getEdit(), "Drums") == "All");
}
