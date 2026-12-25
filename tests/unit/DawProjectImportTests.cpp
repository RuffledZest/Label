// DAWproject import (daw/DawProjectImport): a song exported by Label comes back the same, and files
// written the way other programs do (compressed, clips in clips, loops, dB, seconds) land where they
// play there. Broken and hostile files are refused or come in without harm.
#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Controllers.h"
#include "daw/DawProject.h"
#include "daw/DawProjectImport.h"
#include "daw/Folders.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/Sends.h"
#include "daw/Tempo.h"
#include "daw/WarpMarkers.h"

using namespace label;
using namespace label::test;

namespace
{
    using tracktion::BeatDuration;
    using tracktion::BeatPosition;
    using tracktion::TimeDuration;
    using tracktion::TimePosition;

    juce::AudioFormatManager& formats()     { return engine().getAudioFileFormatManager().readFormatManager; }

    te::AudioTrack& addTrack (te::Edit& edit, const char* kind, const char* name)
    {
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        track->setName (name);
        instruments::setKind (*track, kind);
        return *track;
    }

    tracktion::TimeRange seconds (double from, double to)
    {
        return { TimePosition::fromSeconds (from), TimePosition::fromSeconds (to) };
    }

    te::WaveAudioClip& addWave (te::AudioTrack& track, const juce::File& file, double from, double to, double offset = 0)
    {
        auto clip = track.insertWaveClip (file.getFileNameWithoutExtension(), file, { seconds (from, to), {} }, false);
        REQUIRE (clip != nullptr);
        playAsRecorded (*clip, seconds (from, to), TimeDuration::fromSeconds (offset));
        return *clip;
    }

    te::AudioTrack& trackNamed (te::Edit& edit, const juce::String& name)
    {
        for (auto* t : te::getAudioTracks (edit))
            if (t->getName() == name)
                return *t;
        FAIL ("no track named " << name);
        std::abort();
    }

    te::WaveAudioClip& waveIn (te::AudioTrack& track, int index = 0)
    {
        REQUIRE (index < track.getClips().size());
        auto* wave = dynamic_cast<te::WaveAudioClip*> (track.getClips()[index]);
        REQUIRE (wave != nullptr);
        return *wave;
    }

    te::MidiClip& midiIn (te::AudioTrack& track, int index = 0)
    {
        REQUIRE (index < track.getClips().size());
        auto* midi = dynamic_cast<te::MidiClip*> (track.getClips()[index]);
        REQUIRE (midi != nullptr);
        return *midi;
    }

    dawproject::Placed bringIn (Project& song, const juce::File& file)
    {
        juce::String error;
        const auto package = dawproject::open (file, song.getAudioFolder(), song.getBundle(), formats(), error);
        INFO (error);
        REQUIRE (package.project != nullptr);
        return dawproject::place (song, package);
    }

    /** A .dawproject as another program would write it: compressed. */
    juce::File zipped (const TempFolder& temp, const juce::String& project, const std::vector<std::pair<juce::File, juce::String>>& files = {})
    {
        juce::ZipFile::Builder zip;
        zip.addEntry (new juce::MemoryInputStream (project.toRawUTF8(), project.getNumBytesAsUTF8(), true), 9, "project.xml", juce::Time());
        for (const auto& [file, path] : files)
            zip.addFile (file, 9, path);
        const auto target = temp.dir.getNonexistentChildFile ("Other", ".dawproject");
        juce::FileOutputStream out (target);
        REQUIRE (zip.writeToStream (out, nullptr));
        return target;
    }

    juce::String song (const juce::String& structure, const juce::String& lanes, const juce::String& more = {}, const juce::String& meter = "numerator=\"4\" denominator=\"4\"")
    {
        return "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Project version=\"1.0\"><Application name=\"Other\" version=\"1\"/>"
               "<Transport><Tempo unit=\"bpm\" value=\"120\" id=\"t\"/><TimeSignature " + meter + " id=\"m\"/></Transport>"
               "<Structure>" + structure + "</Structure><Arrangement><Lanes timeUnit=\"beats\">" + lanes + "</Lanes>" + more + "</Arrangement></Project>";
    }

    double beatsOf (te::Clip& clip)     { return clip.getStartBeat().inBeats(); }
}

TEST_CASE ("DAWproject import: a song Label exported comes back the same")
{
    TempFolder temp;
    const auto file = writeSine (temp.dir.getChildFile ("beat.wav"), 4.0);
    const auto target = temp.dir.getChildFile ("Song.dawproject");

    {
        auto from = Project::createUntitled (engine());
        auto& edit = from->getEdit();
        tempo::setMeters (edit, { { 0, 6 }, { 12, 9 } }, 8);
        std::vector<tempo::Change> tempos { { 0, 100 }, { 6, 140 }, { 12, 90 } };
        tempos[0].ramp = true;
        tempo::setChanges (edit, tempos);
        CHECK (markers::add (edit, 6, "Chorus", markers::colours()[0]).isEmpty());

        auto& keys = addTrack (edit, "instrument", "Keys");
        keys.setColour (juce::Colour (0xff336699));
        keys.getVolumePlugin()->setVolumeDb (-6.0f);
        keys.getVolumePlugin()->setPan (-0.5f);
        keys.setMute (true);
        auto midi = keys.insertMIDIClip ("Riff", seconds (1.0, 4.0), nullptr);
        REQUIRE (midi != nullptr);
        midi->getSequence().addNote (60, BeatPosition::fromBeats (0.5), BeatDuration::fromBeats (1.5), 90, 0, nullptr);
        midi->getSequence().addNote (67, BeatPosition::fromBeats (3), BeatDuration::fromBeats (1), 30, 0, nullptr);
        CHECK (controllers::setLane (*midi, "cc1", juce::Array<juce::var> { 1.0, 64, 2.0, 0 }, nullptr).isEmpty());
        CHECK (controllers::setLane (*midi, "pitchBend", juce::Array<juce::var> { 1.0, 4096 }, nullptr).isEmpty());

        auto& hall = addTrack (edit, "audio", "Hall");
        sends::makeBus (hall, 3);
        auto* send = sends::addSend (keys, 3, -12.0f);
        REQUIRE (send != nullptr);

        auto* folder = folders::create (edit, "Band", juce::Colour (0xffaa3322), te::TrackInsertPoint::getEndOfTracks (edit));
        REQUIRE (folder != nullptr);
        folders::volumeOf (*folder)->setVolumeDb (-3.0f);
        auto& drums = addTrack (edit, "audio", "Loops");
        edit.moveTrack (&drums, te::TrackInsertPoint (folder, nullptr));
        auto& plain = addWave (drums, file, 1.0, 3.0, 0.5);
        plain.setFadeIn (TimeDuration::fromSeconds (0.1));
        plain.setFadeOut (TimeDuration::fromSeconds (0.2));
        auto& fast = addWave (drums, file, 4.0, 5.0, 0.0);
        CHECK (clipstretch::setSpeed (fast, 2.0).isEmpty());
        fast.setPosition ({ seconds (4.0, 5.0), TimeDuration::fromSeconds (0.25) });
        fast.setMuted (true);
        auto& following = addWave (drums, file, 6.0, 8.0);
        REQUIRE (cliptempo::setFollows (following, true, 80.0).isEmpty());
        const auto pin = warp::add (following, 1.0);
        REQUIRE (std::holds_alternative<int> (pin));
        warp::move (following, std::get<int> (pin), 1.4);
        following.setPosition ({ seconds (6.0, 7.5), TimeDuration::fromSeconds (0.3) });

        CHECK (automation::setPoints (*drums.getVolumePlugin()->volParam, juce::Array<juce::var> { 0.0, 0.2, 0.0, 3.0, 0.7, 0.0 }, nullptr));

        juce::String error;
        const auto made = dawproject::read (edit, error);
        REQUIRE (made.has_value());
        REQUIRE (dawproject::write (*made, target, formats()).wasOk());

        // Then into a new song.
        auto to = Project::createUntitled (engine());
        auto& back = to->getEdit();
        const auto placed = bringIn (*to, target);
        CHECK (placed.tracks.size() == 4);
        CHECK (placed.warnings.size() == 1); // which instrument plays the notes

        CHECK (tempo::changesOf (back) == tempo::changesOf (edit));
        CHECK (tempo::metersOf (back) == tempo::metersOf (edit));
        CHECK (tempo::denominatorOf (back) == 8);
        REQUIRE (markers::listOf (back).size() == 1);
        CHECK (markers::listOf (back)[0].name == "Chorus");
        CHECK (markers::listOf (back)[0].colour == markers::colours()[0]);
        CHECK (markers::listOf (back)[0].beat == doctest::Approx (6));

        auto& keys2 = trackNamed (back, "Keys");
        CHECK (instruments::kindOf (keys2) == "instrument");
        CHECK (instruments::userPlugins (keys2).size() == 1);
        CHECK (keys2.getColour() == juce::Colour (0xff336699));
        CHECK (keys2.isMuted (false));
        CHECK (keys2.getVolumePlugin()->getVolumeDb() == doctest::Approx (-6.0).epsilon (0.01));
        CHECK (keys2.getVolumePlugin()->getPan() == doctest::Approx (-0.5).epsilon (0.01));
        auto& midi2 = midiIn (keys2);
        CHECK (midi2.getName() == "Riff");
        CHECK (midi2.getPosition().getStart().inSeconds() == doctest::Approx (1.0));
        CHECK (midi2.getPosition().getEnd().inSeconds() == doctest::Approx (4.0));
        REQUIRE (midi2.getSequence().getNumNotes() == 2);
        CHECK (midi2.getSequence().getNote (0)->getStartBeat().inBeats() == doctest::Approx (0.5));
        CHECK (midi2.getSequence().getNote (0)->getLengthBeats().inBeats() == doctest::Approx (1.5));
        CHECK (midi2.getSequence().getNote (0)->getVelocity() == 90);
        CHECK (midi2.getSequence().getNote (1)->getNoteNumber() == 67);
        const auto lanes = controllers::toJson (midi2);
        REQUIRE (lanes["cc1"].size() == 4);
        CHECK ((double) lanes["cc1"][0] == doctest::Approx (1.0));
        CHECK ((int) lanes["cc1"][1] == 64);
        CHECK ((int) lanes["cc1"][3] == 0);
        CHECK ((int) lanes["pitchBend"][1] == 4096);

        auto& hall2 = trackNamed (back, "Hall");
        CHECK (sends::isBus (hall2));
        REQUIRE (sends::sendsOf (keys2).size() == 1);
        CHECK (sends::sendsOf (keys2)[0]->getBusNumber() == sends::busNumberOf (hall2));
        CHECK (sends::sendsOf (keys2)[0]->getGainDb() == doctest::Approx (-12.0).epsilon (0.01));

        auto& drums2 = trackNamed (back, "Loops");
        auto* folder2 = folders::folderOf (drums2);
        REQUIRE (folder2 != nullptr);
        CHECK (folders::nameOf (*folder2) == "Band");
        CHECK (folders::volumeDbOf (*folder2) == doctest::Approx (-3.0).epsilon (0.01));
        REQUIRE (drums2.getClips().size() == 3);
        for (int i = 0; i < 3; ++i)
        {
            auto& was = waveIn (drums, i);
            auto& is = waveIn (drums2, i);
            INFO ("clip " << i);
            CHECK (is.getPosition().getStart().inSeconds() == doctest::Approx (was.getPosition().getStart().inSeconds()));
            CHECK (is.getPosition().getEnd().inSeconds() == doctest::Approx (was.getPosition().getEnd().inSeconds()));
            CHECK (is.getPosition().getOffset().inSeconds() == doctest::Approx (was.getPosition().getOffset().inSeconds()));
            CHECK (is.getFadeIn().inSeconds() == doctest::Approx (was.getFadeIn().inSeconds()));
            CHECK (is.getFadeOut().inSeconds() == doctest::Approx (was.getFadeOut().inSeconds()));
            CHECK (is.isMuted() == was.isMuted());
            CHECK (cliptempo::follows (is) == cliptempo::follows (was));
            CHECK (cliptempo::speedOf (is) == doctest::Approx (cliptempo::speedOf (was)));
            CHECK (is.getSourceFileReference().getFile().isAChildOf (to->getAudioFolder()));
        }
        CHECK (cliptempo::bpmOf (waveIn (drums2, 2)) == doctest::Approx (80.0));
        REQUIRE (warp::markersOf (waveIn (drums2, 2)).size() == 1);
        CHECK (warp::markersOf (waveIn (drums2, 2))[0].source == doctest::Approx (1.0));
        CHECK (warp::markersOf (waveIn (drums2, 2))[0].at == doctest::Approx (1.4));
        CHECK (to->getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == 1); // one copy for the three

        auto &curve = drums.getVolumePlugin()->volParam->getCurve(), &curve2 = drums2.getVolumePlugin()->volParam->getCurve();
        for (const auto time : { 0.0, 0.7, 1.5, 2.9, 5.0 })
            CHECK (curve2.getValueAt (TimePosition::fromSeconds (time), 0.0f) == doctest::Approx (curve.getValueAt (TimePosition::fromSeconds (time), 0.0f)).epsilon (0.02));
    }
}

TEST_CASE ("DAWproject import: clips in clips, loops, copies and the tempo's beats, as other programs write them")
{
    TempFolder temp;
    const auto file = writeSine (temp.dir.getChildFile ("loop.wav"), 2.0); // 4 beats at 120
    const auto audio = juce::String ("<Audio channels=\"2\" duration=\"2.0\" sampleRate=\"48000\"><File path=\"samples/loop.wav\"/></Audio>");
    const auto warps = "<Warps contentTimeUnit=\"seconds\" timeUnit=\"beats\">" + audio + "<Warp time=\"0\" contentTime=\"0\"/><Warp time=\"4\" contentTime=\"2\"/></Warps>";
    const auto text = song (
        "<Track contentType=\"audio\" id=\"a\" name=\"Loop\"><Channel role=\"regular\"><Volume unit=\"decibel\" value=\"-9\" id=\"v\"/><Pan unit=\"linear\" min=\"-1\" max=\"1\" value=\"0.5\"/></Channel></Track>"
        "<Track contentType=\"notes\" id=\"n\" name=\"Lead\"/><Track contentType=\"notes\" id=\"d\" name=\"Beat\"/><Track contentType=\"notes audio\" id=\"h\" name=\"Both\"/>",
        // Bitwig's shape: the clip holds a list of audio events. This one starts at the file's beat 1.
        "<Lanes track=\"a\"><Clips><Clip time=\"4\" duration=\"3\" playStart=\"1\" name=\"Cut\"><Clips><Clip time=\"0\" duration=\"4\" contentTimeUnit=\"beats\" playStart=\"0\">" + warps + "</Clip></Clips></Clip></Clips>"
        "<Points unit=\"decibel\"><Target parameter=\"v\"/><RealPoint time=\"0\" value=\"-9\"/><RealPoint time=\"4\" value=\"0\"/></Points></Lanes>"
        // A 2-beat loop played for 5 beats, from its second beat; then a copy of it at beat 8.
        "<Lanes track=\"n\"><Clips><Clip id=\"c\" time=\"0\" duration=\"5\" playStart=\"1\" loopStart=\"0\" loopEnd=\"2\"><Notes><Note time=\"0\" duration=\"0.5\" key=\"60\" vel=\"1\"/><Note time=\"1\" duration=\"0.5\" key=\"64\"/></Notes></Clip>"
        "<Clip time=\"8\" duration=\"1\" reference=\"c\" enable=\"false\"/></Clips></Lanes>"
        "<Lanes track=\"d\"><Notes><Note time=\"2\" duration=\"1\" channel=\"9\" key=\"36\" vel=\"0.5\"/></Notes></Lanes>"
        "<Lanes track=\"h\"><Clips><Clip time=\"0\" duration=\"4\"><Notes><Note time=\"0\" duration=\"1\" key=\"50\"/></Notes></Clip><Clip time=\"4\" duration=\"4\">" + warps + "</Clip></Clips></Lanes>");

    auto to = Project::createUntitled (engine());
    auto& edit = to->getEdit();
    const auto placed = bringIn (*to, zipped (temp, text, { { file, "samples/loop.wav" } }));
    CHECK (placed.tracks.size() == 5);

    auto& loop = trackNamed (edit, "Loop");
    CHECK (loop.getVolumePlugin()->getPan() == doctest::Approx (0.5).epsilon (0.01));
    REQUIRE (loop.getClips().size() == 1);
    auto& cut = waveIn (loop);
    CHECK (cut.getName() == "Cut");
    CHECK (cut.getPosition().getStart().inSeconds() == doctest::Approx (2.0));
    CHECK (cut.getPosition().getLength().inSeconds() == doctest::Approx (1.5));
    CHECK (cut.getPosition().getOffset().inSeconds() == doctest::Approx (0.5));
    CHECK (cliptempo::follows (cut));
    CHECK (cliptempo::bpmOf (cut) == doctest::Approx (120.0));

    // Held at -9 dB, then a jump to 0.
    auto& volume = *loop.getVolumePlugin()->volParam;
    const auto dbAt = [&] (double time) { return te::volumeFaderPositionToDB (volume.getCurve().getValueAt (TimePosition::fromSeconds (time), 0.0f)); };
    CHECK (dbAt (1.9) == doctest::Approx (-9.0).epsilon (0.01));
    CHECK (dbAt (2.1) == doctest::Approx (0.0).epsilon (0.01));

    auto& lead = midiIn (trackNamed (edit, "Lead"));
    std::vector<std::pair<double, int>> heard;
    for (auto* n : lead.getSequence().getNotes())
        heard.push_back ({ n->getStartBeat().inBeats(), n->getNoteNumber() });
    const std::vector<std::pair<double, int>> wanted { { 0, 64 }, { 1, 60 }, { 2, 64 }, { 3, 60 }, { 4, 64 } };
    REQUIRE (heard.size() == wanted.size());
    for (size_t i = 0; i < wanted.size(); ++i)
    {
        CHECK (heard[i].first == doctest::Approx (wanted[i].first));
        CHECK (heard[i].second == wanted[i].second);
    }
    auto& copy = midiIn (trackNamed (edit, "Lead"), 1);
    CHECK (beatsOf (copy) == doctest::Approx (8));
    CHECK (copy.isMuted());
    CHECK (copy.getSequence().getNumNotes() == 1); // the original's first beat
}

TEST_CASE ("DAWproject import: a looped drum file, a copy of notes by their id, and a crossfade")
{
    TempFolder temp;
    const auto file = writeSine (temp.dir.getChildFile ("drum.wav"), 2.823541666666667); // 8 beats at 170
    // The first clip is laid out as the example in the format's own README.
    const auto warps = juce::String ("<Warps contentTimeUnit=\"seconds\" timeUnit=\"beats\"><Audio algorithm=\"stretch\" channels=\"2\" duration=\"2.823541666666667\" sampleRate=\"48000\">"
                                     "<File path=\"audio/drum.wav\"/></Audio><Warp time=\"0.0\" contentTime=\"0.0\"/><Warp time=\"8.00003433227539\" contentTime=\"2.823541666666667\"/></Warps>");
    auto to = Project::createUntitled (engine());
    auto& edit = to->getEdit();
    bringIn (*to, zipped (temp, song (
        "<Track contentType=\"audio\" id=\"a\" name=\"Drumloop\"/><Track contentType=\"notes\" id=\"n\" name=\"Bass\"/><Track contentType=\"audio\" id=\"x\" name=\"Cross\"/>",
        "<Lanes track=\"a\"><Clips><Clip time=\"0.0\" duration=\"12\" playStart=\"0.0\" loopStart=\"0.0\" loopEnd=\"8.00003433227539\" fadeTimeUnit=\"beats\" fadeInTime=\"0.0\" fadeOutTime=\"0.5\" name=\"Drumfunk\">"
        "<Clips><Clip time=\"0.0\" duration=\"8.00003433227539\" contentTimeUnit=\"beats\" playStart=\"0.0\" fadeTimeUnit=\"beats\" fadeInTime=\"0.0\" fadeOutTime=\"0.0\">" + warps + "</Clip></Clips></Clip></Clips></Lanes>"
        "<Lanes track=\"n\"><Clips><Clip time=\"0\" duration=\"4\"><Notes id=\"riff\"><Note time=\"0\" duration=\"1\" channel=\"0\" key=\"40\" vel=\"0.8\" rel=\"0.8\"/></Notes></Clip>"
        "<Clip time=\"8\" playStart=\"0\" playStop=\"2\" reference=\"riff\"/></Clips></Lanes>"
        "<Lanes track=\"x\"><Clips><Clip time=\"4\" duration=\"1\" playStart=\"2\" fadeTimeUnit=\"beats\" fadeInTime=\"-1\">" + warps + "</Clip></Clips></Lanes>"),
        { { file, "audio/drum.wav" } }));

    auto& loop = trackNamed (edit, "Drumloop");
    REQUIRE (loop.getClips().size() == 2); // 8 beats, then 4 of the next time round
    CHECK (waveIn (loop, 0).getPosition().getEnd().inSeconds() == doctest::Approx (4.0));
    CHECK (waveIn (loop, 1).getPosition().getEnd().inSeconds() == doctest::Approx (6.0));
    CHECK (waveIn (loop, 1).getPosition().getOffset().inSeconds() == doctest::Approx (0.0));
    CHECK (cliptempo::bpmOf (waveIn (loop, 0)) == doctest::Approx (170.0).epsilon (0.001));
    CHECK (waveIn (loop, 0).getFadeOut().inSeconds() == doctest::Approx (0.0));
    CHECK (waveIn (loop, 1).getFadeOut().inSeconds() == doctest::Approx (0.25));

    auto& copy = midiIn (trackNamed (edit, "Bass"), 1);
    CHECK (beatsOf (copy) == doctest::Approx (8));
    CHECK (copy.getPosition().getLength().inSeconds() == doctest::Approx (1.0));
    CHECK (copy.getSequence().getNumNotes() == 1);

    auto& cross = waveIn (trackNamed (edit, "Cross"));
    CHECK (cross.getPosition().getStart().inSeconds() == doctest::Approx (1.5));
    CHECK (cross.getPosition().getEnd().inSeconds() == doctest::Approx (2.5));
    CHECK (cross.getPosition().getOffset().inSeconds() == doctest::Approx (0.5));
    CHECK (cross.getFadeIn().inSeconds() == doctest::Approx (0.5));
}

TEST_CASE ("DAWproject import: into a song with clips, its own tempo stays and bars line up")
{
    TempFolder temp;
    auto to = Project::createUntitled (engine());
    auto& edit = to->getEdit();
    tempo::setBpm (edit, 0, 60.0);
    addWave (addTrack (edit, "audio", "Mine"), writeSine (temp.dir.getChildFile ("mine.wav"), 1.0), 0, 1);
    edit.getMasterVolumePlugin()->setVolumeDb (-4.0f);

    const auto placed = bringIn (*to, zipped (temp, song (
        "<Track contentType=\"notes\" id=\"n\" name=\"Lead\"><Channel role=\"regular\" destination=\"x\"/></Track><Track id=\"m\" name=\"Master\"><Channel id=\"mm\" role=\"master\"><Volume id=\"mv\" unit=\"linear\" value=\"0.1\"/></Channel></Track>",
        "<Lanes track=\"n\"><Clips><Clip time=\"4\" duration=\"4\"><Notes><Note time=\"1\" duration=\"1\" key=\"60\"/></Notes></Clip></Clips></Lanes>"
        "<Lanes track=\"m\"><Points><Target parameter=\"mv\"/><RealPoint time=\"0\" value=\"0.5\"/></Points></Lanes>",
        "<Markers><Marker time=\"4\" name=\"Theirs\"/></Markers>")));
    CHECK (placed.tracks.size() == 1);
    CHECK (placed.warnings.size() == 3); // the song's own tempo, the instrument, the track that played elsewhere
    CHECK (tempo::changesOf (edit).front().bpm == doctest::Approx (60.0));
    CHECK (markers::listOf (edit).empty());
    CHECK (edit.getMasterVolumePlugin()->getVolumeDb() == doctest::Approx (-4.0).epsilon (0.01));
    auto& clip = midiIn (trackNamed (edit, "Lead"));
    CHECK (clip.getPosition().getStart().inSeconds() == doctest::Approx (4.0)); // bar 2 at 60
    CHECK (clip.getSequence().getNote (0)->getStartBeat().inBeats() == doctest::Approx (1.0));
}

TEST_CASE ("DAWproject import: files that are broken, or up to no good")
{
    TempFolder temp;
    auto to = Project::createUntitled (engine());
    juce::String error;
    const auto openIt = [&] (const juce::File& file) { return dawproject::open (file, to->getAudioFolder(), to->getBundle(), formats(), error); };

    const auto notZip = temp.dir.getChildFile ("Not.dawproject");
    REQUIRE (notZip.replaceWithText ("hello"));
    CHECK (openIt (notZip).project == nullptr);
    CHECK (error == "Not.dawproject isn't a DAWproject file that can be read.");
    CHECK (openIt (zipped (temp, "<Project><unclosed>")).project == nullptr);
    CHECK (openIt (zipped (temp, "<Else/>")).project == nullptr);

    // A path out of the folder, a file that isn't audio, one that isn't there, one on another computer.
    const auto text = temp.dir.getChildFile ("text.wav");
    REQUIRE (text.replaceWithText ("not audio"));
    const auto good = writeSine (temp.dir.getChildFile ("good.wav"), 1.0);
    const auto clip = [] (const juce::String& path, const juce::String& more = {})
    {
        return "<Clip time=\"0\" duration=\"2\"><Audio><File path=\"" + path + "\"" + more + "/></Audio></Clip>";
    };
    const auto file = zipped (temp, song ("<Track contentType=\"audio\" id=\"a\" name=\"A\"/>",
                                          "<Clips track=\"a\">" + clip ("../../out.wav") + clip ("text.wav") + clip ("gone.wav")
                                              + clip ("//server/share/x.wav", " external=\"true\"") + clip ("good.wav", " external=\"true\"") + "</Clips>"),
                              { { good, "../../out.wav" }, { text, "text.wav" } });
    const auto package = openIt (file);
    REQUIRE (package.project != nullptr);
    CHECK (package.audio.at ("../../out.wav").source.getParentDirectory() == to->getAudioFolder());
    CHECK (package.audio.at ("text.wav").error.startsWith ("text.wav isn't an audio file"));
    CHECK (package.audio.at ("gone.wav").error.isNotEmpty());
    CHECK (package.audio.at ("//server/share/x.wav").error.isNotEmpty());
    CHECK (package.audio.at ("good.wav").error.isEmpty()); // beside the file
    CHECK (to->getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == 2);
    const auto placed = dawproject::place (*to, package);
    REQUIRE (placed.tracks.size() == 1);
    CHECK (trackNamed (to->getEdit(), "A").getClips().size() == 2);
    CHECK (placed.warnings.size() == 3);
    package.discard();
    CHECK (to->getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == 0);
    CHECK (good.existsAsFile());

    // Loops of loops that would go on for years, and numbers that aren't.
    juce::String nested ("<Notes><Note time=\"0\" duration=\"0.01\" key=\"60\"/></Notes>");
    for (int i = 0; i < 4; ++i)
        nested = "<Clips><Clip time=\"0\" duration=\"1e9\" loopStart=\"0\" loopEnd=\"0.01\">" + nested + "</Clip></Clips>";
    auto other = Project::createUntitled (engine());
    const auto many = bringIn (*other, zipped (temp, song ("<Track id=\"a\" name=\"A\"/>", "<Lanes track=\"a\">" + nested
                                                              + "<Clips><Clip time=\"nan\" duration=\"inf\"><Notes><Note key=\"999\"/><Note time=\"-5\" duration=\"-1\" key=\"3\"/></Notes></Clip></Clips></Lanes>")));
    CHECK (many.tracks.size() == 1);
    CHECK (many.warnings.contains ("A clip repeats too many times: only its first repeats came along."));
}

TEST_CASE ("DAWproject import: stopping leaves nothing behind")
{
    TempFolder temp;
    auto to = Project::createUntitled (engine());
    const auto good = writeSine (temp.dir.getChildFile ("good.wav"), 1.0);
    const auto file = zipped (temp, song ("<Track id=\"a\" name=\"A\"/>", "<Clips track=\"a\"><Clip time=\"0\" duration=\"2\"><Audio><File path=\"good.wav\"/></Audio></Clip></Clips>"),
                              { { good, "good.wav" } });
    juce::String error;
    CHECK (dawproject::open (file, to->getAudioFolder(), to->getBundle(), formats(), error, [] { return true; }).project == nullptr);
    CHECK (to->getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == 0);
}
