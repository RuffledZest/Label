// DAWproject export (daw/DawProject): the XML has the song's tracks, mix, clips, curves and tempo in
// the places the format's schema wants them, in quarter notes; the ZIP can be read back by JUCE's
// own reader, with audio that needed it (reversed, a gain of its own) remade.
#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Controllers.h"
#include "daw/DawProject.h"
#include "daw/Folders.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/Sends.h"
#include "daw/Tempo.h"
#include "daw/Vocals.h"
#include "daw/WarpMarkers.h"

#include <set>

using namespace label;
using namespace label::test;

namespace
{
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
        return { tracktion::TimePosition::fromSeconds (from), tracktion::TimePosition::fromSeconds (to) };
    }

    te::WaveAudioClip& addWave (te::AudioTrack& track, const juce::File& file, double from, double to, double offset = 0)
    {
        auto clip = track.insertWaveClip (file.getFileNameWithoutExtension(), file, { seconds (from, to), {} }, false);
        REQUIRE (clip != nullptr);
        playAsRecorded (*clip, seconds (from, to), tracktion::TimeDuration::fromSeconds (offset));
        return *clip;
    }

    te::MidiClip& addMidi (te::AudioTrack& track, double from, double to)
    {
        auto clip = track.insertMIDIClip ("Notes", seconds (from, to), nullptr);
        REQUIRE (clip != nullptr);
        return *clip;
    }

    void addNote (te::MidiClip& clip, int pitch, double start, double length)
    {
        clip.getSequence().addNote (pitch, tracktion::BeatPosition::fromBeats (start), tracktion::BeatDuration::fromBeats (length), 127, 0, nullptr);
    }

    std::unique_ptr<juce::XmlElement> xmlOf (te::Edit& edit, dawproject::Song* made = nullptr)
    {
        juce::String error;
        auto song = dawproject::read (edit, error);
        INFO (error);
        REQUIRE (song.has_value());
        auto xml = juce::parseXML (song->project);
        REQUIRE (xml != nullptr);
        if (made != nullptr)
            *made = *song;
        return xml;
    }

    /** The first element of this kind whose attribute is that, anywhere below. */
    juce::XmlElement* find (juce::XmlElement& in, const juce::String& tag, const juce::String& attribute = {}, const juce::String& value = {})
    {
        for (auto* e : in.getChildIterator())
        {
            if (e->hasTagName (tag) && (attribute.isEmpty() || e->getStringAttribute (attribute) == value))
                return e;
            if (auto* found = find (*e, tag, attribute, value))
                return found;
        }
        return nullptr;
    }

    juce::XmlElement& need (juce::XmlElement& in, const juce::String& tag, const juce::String& attribute = {}, const juce::String& value = {})
    {
        INFO (tag << " " << attribute << " " << value);
        auto* found = find (in, tag, attribute, value);
        REQUIRE (found != nullptr);
        return *found;
    }

    juce::XmlElement& lanesOf (juce::XmlElement& project, const juce::String& trackName)
    {
        return need (project, "Lanes", "track", need (project, "Track", "name", trackName).getStringAttribute ("id"));
    }

    juce::String childrenOf (const juce::XmlElement& e)
    {
        juce::StringArray tags;
        for (auto* c : e.getChildIterator())
            tags.addIfNotAlreadyThere (c->getTagName());
        return tags.joinIntoString (",");
    }

    double num (const juce::XmlElement& e, const char* name)
    {
        REQUIRE (e.hasAttribute (name));
        return e.getDoubleAttribute (name);
    }
}

TEST_CASE ("DAWproject: tracks, folders, a bus and its send, each playing to the right place")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& keys = addTrack (edit, "instrument", "Keys");
    auto& bus = addTrack (edit, "audio", "Hall");
    sends::makeBus (bus, 3);
    auto* send = sends::addSend (keys, 3, -6.0f);
    REQUIRE (send != nullptr);
    auto folder = edit.insertNewFolderTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr, true);
    REQUIRE (folder != nullptr);
    folders::setName (*folder, "Band", nullptr);
    auto& bass = addTrack (edit, "instrument", "Bass");
    edit.moveTrack (&bass, te::TrackInsertPoint (folder.get(), nullptr));
    keys.getVolumePlugin()->setVolumeDb (-6.0f);
    keys.getVolumePlugin()->setPan (-1.0f);
    keys.setMute (true);

    auto xml = xmlOf (edit);
    CHECK (childrenOf (*xml) == "Application,Transport,Structure,Arrangement");
    auto& master = need (*xml, "Channel", "role", "master");
    auto& keysTrack = need (*xml, "Track", "name", "Keys");
    auto& channel = need (keysTrack, "Channel");
    CHECK (keysTrack.getStringAttribute ("contentType") == "notes");
    CHECK (childrenOf (channel) == "Mute,Pan,Sends,Volume");    // the schema's order
    CHECK (channel.getStringAttribute ("destination") == master.getStringAttribute ("id"));
    CHECK (channel.getChildByName ("Mute")->getStringAttribute ("value") == "true");
    CHECK (num (*channel.getChildByName ("Volume"), "value") == doctest::Approx (0.5012).epsilon (0.002));
    CHECK (num (*channel.getChildByName ("Pan"), "value") == doctest::Approx (0.0));

    auto& hall = need (need (*xml, "Track", "name", "Hall"), "Channel");
    auto& sent = need (channel, "Send");
    CHECK (hall.getStringAttribute ("role") == "effect");
    CHECK (sent.getStringAttribute ("destination") == hall.getStringAttribute ("id"));
    CHECK (sent.getStringAttribute ("type") == "post");
    CHECK (num (need (sent, "Volume"), "value") == doctest::Approx (0.5012).epsilon (0.002));

    auto& band = need (*xml, "Track", "name", "Band");
    CHECK (childrenOf (band) == "Channel,Track");
    CHECK (band.getChildByName ("Channel")->getStringAttribute ("role") == "submix");
    CHECK (need (need (band, "Track", "name", "Bass"), "Channel").getStringAttribute ("destination") == band.getChildByName ("Channel")->getStringAttribute ("id"));

    // A VCA only moves faders: its tracks play past it.
    folders::setVca (*folder, true, nullptr);
    xml = xmlOf (edit);
    auto& vca = need (*xml, "Track", "name", "Band");
    CHECK (vca.getChildByName ("Channel")->getStringAttribute ("role") == "vca");
    CHECK (need (need (vca, "Track", "name", "Bass"), "Channel").getStringAttribute ("destination") == "channel-master");

    // Every id is there once, and everything pointed at exists.
    std::set<juce::String> ids;
    juce::StringArray wanted;
    const std::function<void (juce::XmlElement&)> walk = [&] (juce::XmlElement& e)
    {
        if (e.hasAttribute ("id"))
            CHECK (ids.insert (e.getStringAttribute ("id")).second);
        for (const auto* name : { "destination", "track", "parameter" })
            if (e.hasAttribute (name))
                wanted.add (e.getStringAttribute (name));
        for (auto* c : e.getChildIterator())
            walk (*c);
    };
    walk (*xml);
    CHECK (wanted.size() > 3);
    for (const auto& id : wanted)
        CHECK_MESSAGE (ids.count (id) == 1, id);
}

TEST_CASE ("DAWproject: notes, controllers, tempo and markers count in quarter notes, in 6/8 too")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setMeters (edit, { { 0, 6 }, { 12, 3 } }, 8);
    tempo::setBpm (edit, 0, 120.0);
    REQUIRE (tempo::add (edit, 12.0, 60.0).isEmpty());
    REQUIRE (markers::add (edit, 6.0, "Verse", {}).isEmpty());

    // An eighth is 0.25 s at 120 quarter notes a minute.
    auto& clip = addMidi (addTrack (edit, "instrument", "Keys"), 0.5, 2.0); // eighths 2 to 8
    addNote (clip, 60, 0, 2);
    addNote (clip, 64, 5, 4);   // runs past the clip's end
    juce::Array<juce::var> wheel { 1.0, 127, 3.0, 0 };
    REQUIRE (controllers::setLane (clip, "cc1", wheel, nullptr).isEmpty());

    auto xml = xmlOf (edit);
    auto& meter = need (*xml, "TimeSignature");
    CHECK (meter.getIntAttribute ("numerator") == 6);
    CHECK (meter.getIntAttribute ("denominator") == 8);
    auto& arrangement = need (*xml, "Arrangement");
    CHECK (childrenOf (arrangement) == "Lanes,Markers,TempoAutomation,TimeSignatureAutomation");
    CHECK (num (need (arrangement, "Marker", "name", "Verse"), "time") == doctest::Approx (3.0));
    auto& tempos = need (arrangement, "TempoAutomation");
    CHECK (childrenOf (tempos) == "Target,RealPoint");
    CHECK (num (*tempos.getChildElement (2), "time") == doctest::Approx (6.0));
    CHECK (num (*tempos.getChildElement (2), "value") == doctest::Approx (60.0));
    CHECK (num (need (arrangement, "TimeSignaturePoint", "numerator", "3"), "time") == doctest::Approx (6.0));

    auto& c = need (lanesOf (*xml, "Keys"), "Clip");
    CHECK (num (c, "time") == doctest::Approx (1.0));
    CHECK (num (c, "duration") == doctest::Approx (3.0));
    auto& notes = need (c, "Notes");
    REQUIRE (notes.getNumChildElements() == 2);
    CHECK (num (*notes.getChildElement (0), "time") == doctest::Approx (0.0));
    CHECK (num (*notes.getChildElement (0), "duration") == doctest::Approx (1.0));
    CHECK (num (*notes.getChildElement (0), "vel") == doctest::Approx (1.0));
    CHECK (num (*notes.getChildElement (1), "time") == doctest::Approx (2.5));
    CHECK (num (*notes.getChildElement (1), "duration") == doctest::Approx (0.5));

    auto& points = need (c, "Points");
    CHECK (childrenOf (points) == "Target,RealPoint");
    CHECK (points.getChildByName ("Target")->getIntAttribute ("controller") == 1);
    CHECK (num (*points.getChildElement (1), "time") == doctest::Approx (0.5));
    CHECK (num (*points.getChildElement (1), "value") == doctest::Approx (1.0));
}

TEST_CASE ("DAWproject: a MIDI clip that repeats is written out")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 120.0);
    auto& clip = addMidi (addTrack (edit, "instrument", "Keys"), 0, 1.0); // two beats
    addNote (clip, 60, 0, 1);
    cliploop::loopTo (clip, tracktion::TimePosition::fromSeconds (2.5));  // two and a half passes
    REQUIRE (cliploop::loops (clip));

    auto xml = xmlOf (edit);
    auto& notes = need (*xml, "Notes");
    REQUIRE (notes.getNumChildElements() == 3);
    for (int i = 0; i < 3; ++i)
        CHECK (num (*notes.getChildElement (i), "time") == doctest::Approx (2.0 * i));
}

TEST_CASE ("DAWproject: audio clips as recorded, faster, following the tempo, warped and repeating")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 120.0);
    auto& track = addTrack (edit, "audio", "Drums");
    const auto file = writeSine (temp.dir.getChildFile ("beat.wav"), 4.0);

    auto& clip = addWave (track, file, 1.0, 3.0, 0.5);
    clip.setFadeIn (tracktion::TimeDuration::fromSeconds (0.1));
    {
        auto xml = xmlOf (edit);
        auto& c = need (*xml, "Clip");
        CHECK (num (c, "time") == doctest::Approx (2.0));
        CHECK (num (c, "duration") == doctest::Approx (4.0));
        CHECK (c.getStringAttribute ("contentTimeUnit") == "seconds");
        CHECK (num (c, "playStart") == doctest::Approx (0.5));
        CHECK (num (c, "fadeInTime") == doctest::Approx (0.1));
        auto& audio = need (c, "Audio");
        CHECK (childrenOf (c) == "Audio");
        CHECK (num (audio, "duration") == doctest::Approx (4.0));
        CHECK (need (audio, "File").getStringAttribute ("path") == "audio/beat.wav");
    }

    // At its own speed: the file's 4 seconds last 2.
    clip.setSpeedRatio (2.0);
    {
        auto xml = xmlOf (edit);
        auto& warps = need (*xml, "Warps");
        CHECK (childrenOf (warps) == "Audio,Warp");
        CHECK (warps.getStringAttribute ("timeUnit") == "seconds");
        CHECK (num (*warps.getChildElement (2), "time") == doctest::Approx (2.0));
        CHECK (num (*warps.getChildElement (2), "contentTime") == doctest::Approx (4.0));
    }
    clip.setSpeedRatio (1.0);

    // Following the tempo, played at 60: its 4 seconds are 4 beats.
    clip.setPosition ({ seconds (1.0, 3.0), {} });
    REQUIRE (cliptempo::setFollows (clip, true, 60.0).isEmpty());
    {
        auto xml = xmlOf (edit);
        auto& warps = need (*xml, "Warps");
        CHECK (warps.getStringAttribute ("timeUnit") == "beats");
        CHECK (num (*warps.getChildElement (2), "time") == doctest::Approx (4.0));
        CHECK (num (*warps.getChildElement (2), "contentTime") == doctest::Approx (4.0));
        CHECK (num (need (*xml, "Clip"), "duration") == doctest::Approx (2.0)); // 2 s of the file, in 1 s
    }

    // A warp marker: the file's second 1 on beat 1.5.
    const auto index = warp::add (clip, 1.0);
    REQUIRE (std::holds_alternative<int> (index));
    CHECK (warp::move (clip, std::get<int> (index), 1.5) == doctest::Approx (1.5));
    {
        auto xml = xmlOf (edit);
        auto& warps = need (*xml, "Warps");
        REQUIRE (warps.getNumChildElements() == 4);
        CHECK (num (*warps.getChildElement (2), "time") == doctest::Approx (1.5));
        CHECK (num (*warps.getChildElement (2), "contentTime") == doctest::Approx (1.0));
    }

    // Repeating: each pass a clip of its own, from the pass's start.
    clip.removeFromParent();
    auto& loop = addWave (track, file, 0.0, 1.0, 0.25);
    cliploop::loopTo (loop, tracktion::TimePosition::fromSeconds (2.5));
    REQUIRE (cliploop::loops (loop));
    auto xml = xmlOf (edit);
    auto& clips = need (*xml, "Clips");
    REQUIRE (clips.getNumChildElements() == 3);
    const double starts[] { 0.0, 2.0, 4.0 }, lengths[] { 2.0, 2.0, 1.0 };
    for (int i = 0; i < 3; ++i)
    {
        CHECK (num (*clips.getChildElement (i), "time") == doctest::Approx (starts[i]));
        CHECK (num (*clips.getChildElement (i), "duration") == doctest::Approx (lengths[i]));
        CHECK (num (*clips.getChildElement (i), "playStart") == doctest::Approx (0.25));
    }
}

TEST_CASE ("DAWproject: a volume curve goes as gain, close to the fader's own shape")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 120.0);
    auto& track = addTrack (edit, "audio", "Drums");
    auto& volume = *track.getVolumePlugin()->volParam;
    REQUIRE (automation::setPoints (volume, juce::Array<juce::var> { 0.0, 0.0, 0.0, 4.0, 1.0, 0.0 }, nullptr));

    auto xml = xmlOf (edit);
    auto& points = need (lanesOf (*xml, "Drums"), "Points");
    CHECK (points.getChildByName ("Target")->getStringAttribute ("parameter") == need (need (*xml, "Track", "name", "Drums"), "Volume").getStringAttribute ("id"));
    CHECK (points.getNumChildElements() > 4);

    // Straight lines between the points stay within a hundredth of the fader's gain.
    for (double time = 0; time <= 4.0; time += 0.05)
    {
        const auto beat = time * 2.0;
        double value = -1;
        for (int i = 2; i < points.getNumChildElements(); ++i)
        {
            const auto &a = *points.getChildElement (i - 1), &b = *points.getChildElement (i);
            if (beat >= num (a, "time") - 1.0e-6 && beat <= num (b, "time") + 1.0e-6)
                value = juce::jmap (beat, num (a, "time"), num (b, "time"), num (a, "value"), num (b, "value"));
        }
        const auto wanted = te::dbToGain (te::volumeFaderPositionToDB ((float) (time / 4.0)));
        CHECK (std::abs (value - wanted) < 0.01);
    }
}

TEST_CASE ("DAWproject: the ZIP reads back, reversed and louder clips remade, what's left out listed")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    auto& track = addTrack (edit, "audio", juce::String (juce::CharPointer_UTF8 ("Trommeln \xe3\x83\x89")).toRawUTF8());

    // A ramp, so the first sample tells which way it plays.
    const auto file = temp.dir.getChildFile (juce::String::fromUTF8 ("\xe3\x83\x89\xe3\x83\xa9\xe3\x83\xa0 loop.wav"));
    {
        juce::AudioBuffer<float> ramp (1, 48000);
        for (int i = 0; i < 48000; ++i)
            ramp.setSample (0, i, 0.1f + 0.2f * (float) i / 48000.0f);
        std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
        REQUIRE (out != nullptr);
        auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (ramp, 0, 48000));
    }
    addWave (track, file, 0, 1);
    auto& changed = addWave (track, file, 2, 3);
    changed.setIsReversed (true);
    changed.setGainDB (6.0f);
    instruments::appendUserPlugin (addTrack (edit, "instrument", "Keys"), instruments::create (edit, "keys"));

    dawproject::Song made;
    auto xml = xmlOf (edit, &made);
    CHECK (made.leftOut == juce::StringArray { "plugins" });
    REQUIRE (made.media.size() == 2);

    const auto target = temp.dir.getChildFile ("Song.dawproject");
    REQUIRE (target.replaceWithText ("an older export"));
    const auto result = dawproject::write (made, target, formats);
    INFO (result.getErrorMessage());
    REQUIRE (result.wasOk());

    juce::ZipFile zip (target);
    REQUIRE (zip.getNumEntries() == 4);
    CHECK (zip.getEntry (0)->filename == "project.xml");
    CHECK (zip.getEntry (1)->filename == "metadata.xml");
    CHECK (std::unique_ptr<juce::InputStream> (zip.createStreamForEntry (0))->readEntireStreamAsString() == made.project);

    const auto read = [&] (const juce::String& path)
    {
        std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (zip.getIndexOfFileName (path)));
        REQUIRE (in != nullptr);
        auto data = std::make_unique<juce::MemoryBlock>();
        in->readIntoMemoryBlock (*data);
        std::unique_ptr<juce::AudioFormatReader> reader (juce::WavAudioFormat().createReaderFor (new juce::MemoryInputStream (*data, true), true));
        REQUIRE (reader != nullptr);
        CHECK (reader->lengthInSamples == 48000);
        juce::AudioBuffer<float> sound (1, 48000);
        reader->read (&sound, 0, 48000, 0, true, true);
        return sound;
    };
    const auto plain = read ("audio/loop.wav"), turned = read ("audio/loop reversed.wav");
    CHECK (plain.getSample (0, 0) == doctest::Approx (0.1).epsilon (0.001));
    CHECK (turned.getSample (0, 0) == doctest::Approx (0.3 * 1.9953).epsilon (0.001));
    CHECK (turned.getSample (0, 47999) == doctest::Approx (0.1 * 1.9953).epsilon (0.001));

    // Every file a clip names is in the ZIP.
    const std::function<void (juce::XmlElement&)> walk = [&] (juce::XmlElement& e)
    {
        if (e.hasTagName ("File"))
            CHECK (zip.getIndexOfFileName (e.getStringAttribute ("path")) >= 0);
        for (auto* c : e.getChildIterator())
            walk (*c);
    };
    walk (*xml);

    // Stopped halfway: the older file stays, and nothing is left beside it.
    REQUIRE (target.replaceWithText ("an older export"));
    CHECK (dawproject::write (made, target, formats, [] { return true; }).failed());
    CHECK (target.loadFileAsString() == "an older export");
    CHECK (temp.dir.findChildFiles (juce::File::findFiles, false).size() == 2);

    // A file gone missing: the clip is left out, and it's said.
    REQUIRE (file.deleteFile());
    changed.removeFromParent();
    engine().getAudioFileManager().checkFilesForChanges();
    xml = xmlOf (edit, &made);
    CHECK (made.leftOut.contains ("missing"));
    CHECK (find (*xml, "Audio") == nullptr);
}

TEST_CASE ("DAWproject: a song without tracks has nothing to export")
{
    auto song = Project::createUntitled (engine());
    juce::String error;
    CHECK_FALSE (dawproject::read (song->getEdit(), error).has_value());
    CHECK (error.isNotEmpty());
}
