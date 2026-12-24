// A voice per clip (Vocal Pro step 4): a clip can sing with its own voice instead of its track's,
// so one track can hold a duet.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Vocals.h"

using namespace label;
using namespace label::test;

namespace
{
    /** A second voice: the test voicebank without ら, so a clip sung by it reports ら missing and
        one sung by the track's voice doesn't. */
    juce::File makeVoiceWithoutRa (const juce::File& parent)
    {
        const auto folder = makeTestVoicebank (parent.getChildFile ("Second Voice"));
        const auto oto = folder.getChildFile ("oto.ini");

        // oto.ini is Shift-JIS: ら is 0x82 0xE7, and its line starts with its file name "ら.wav".
        juce::MemoryBlock bytes;
        REQUIRE (oto.loadFileAsData (bytes));
        const char ra[] { (char) 0x82, (char) 0xE7, '.', 'w', 'a', 'v', 0 };
        juce::MemoryOutputStream kept;
        int removed = 0;

        for (int start = 0; start < (int) bytes.getSize();)
        {
            auto end = start;
            while (end < (int) bytes.getSize() && static_cast<const char*> (bytes.getData())[end] != '\n')
                ++end;

            const auto* line = static_cast<const char*> (bytes.getData()) + start;
            const auto length = juce::jmin (end + 1, (int) bytes.getSize()) - start;

            if (length >= 6 && std::memcmp (line, ra, 6) == 0)
                ++removed;
            else
                kept.write (line, (size_t) length);

            start = end + 1;
        }

        REQUIRE (removed > 0);
        REQUIRE (oto.replaceWithData (kept.getData(), kept.getDataSize()));
        return folder;
    }

    struct Duet
    {
        std::unique_ptr<Project> song;
        te::AudioTrack* track = nullptr;
        VocalPlugin* vocal = nullptr;
        te::MidiClip* first = nullptr;
        te::MidiClip* second = nullptr;
    };

    te::MidiClip* addPhrase (te::AudioTrack& track, const juce::String& name, double from)
    {
        // さ く ら, a beat each (0.5 s at 120 bpm), in a clip 1.5 s long.
        auto clip = track.insertMIDIClip (name, { tracktion::TimePosition::fromSeconds (from), tracktion::TimePosition::fromSeconds (from + 1.5) }, nullptr);
        REQUIRE (clip != nullptr);
        const char* lyrics[] { "さ", "く", "ら" };

        for (int i = 0; i < 3; ++i)
        {
            auto* note = clip->getSequence().addNote (69 + i, tracktion::BeatPosition::fromBeats (i), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            REQUIRE (note != nullptr);
            vocals::setLyric (*note, juce::String::fromUTF8 (lyrics[i]), nullptr);
        }

        return clip.get();
    }

    /** A vocal track (the test voice) with two clips of さくら: at 1 s and at `secondAt`. */
    Duet makeDuet (double secondAt)
    {
        Duet d;
        d.song = Project::createUntitled (engine());
        auto& edit = d.song->getEdit();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        d.track = track.get();
        d.track->setName ("Duet");
        instruments::setKind (*d.track, "vocal");
        d.track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
        d.vocal = vocals::pluginOf (*d.track);
        REQUIRE (d.vocal != nullptr);
        d.vocal->setVoiceFolder (sharedTestVoicebank(), nullptr);
        d.first = addPhrase (*d.track, "Her", 1.0);
        d.second = addPhrase (*d.track, "Him", secondAt);
        return d;
    }

    float peakBetween (const juce::AudioBuffer<float>& audio, double rate, double from, double to)
    {
        const auto first = juce::jlimit (0, audio.getNumSamples(), (int) (from * rate));
        const auto last = juce::jlimit (first, audio.getNumSamples(), (int) (to * rate));
        return last > first ? audio.getMagnitude (0, first, last - first) : 0.0f;
    }
}

TEST_CASE ("voices that moved are found from one of them, and only when they are missing")
{
    TempFolder temp;
    const auto old = temp.dir.getChildFile ("Old"), now = temp.dir.getChildFile ("New");
    for (const auto* name : { "Teto", "Ritsu" })
        REQUIRE (now.getChildFile (name).createDirectory());
    const auto was = [&] (const juce::String& name) { return old.getChildFile (name).getFullPathName(); };

    auto d = makeDuet (4.0);
    auto& edit = d.song->getEdit();
    d.vocal->setVoicePath (was ("Teto"), nullptr);
    vocals::setVoicePath (*d.first, was ("Ritsu"), nullptr);
    vocals::setVoicePath (*d.second, was ("Defoko"), nullptr); // not in the new folder

    const auto moved = vocals::movedWith (edit, was ("Teto"), now.getChildFile ("Teto"));
    REQUIRE (moved.size() == 2);
    CHECK (moved[1].first == was ("Ritsu"));
    CHECK (moved[1].second == now.getChildFile ("Ritsu"));

    auto& um = edit.getUndoManager();
    um.beginNewTransaction();
    CHECK (vocals::follow (edit, moved, &um) == 2);
    CHECK (d.vocal->getVoicePath() == now.getChildFile ("Teto").getFullPathName());
    CHECK (vocals::voicePathOf (*d.first) == now.getChildFile ("Ritsu").getFullPathName());
    CHECK (vocals::voicePathOf (*d.second) == was ("Defoko"));
    um.undo();
    CHECK (d.vocal->getVoicePath() == was ("Teto"));

    // Another voice in its place is a choice for that track alone; so is changing one that's there.
    CHECK (vocals::movedWith (edit, was ("Teto"), now.getChildFile ("Ritsu")).empty());
    CHECK (vocals::movedWith (edit, now.getChildFile ("Teto").getFullPathName(), temp.dir.getChildFile ("Teto")).empty());
    CHECK (vocals::movedWith (edit, {}, now.getChildFile ("Teto")).empty());

    // A song from another system: its paths mean nothing here, but their ends do.
    d.vocal->setVoicePath ("Q:\\Voices\\Teto", nullptr);
    vocals::setVoicePath (*d.first, "Q:\\Voices\\Ritsu", nullptr);
    vocals::setVoicePath (*d.second, "/home/me/voices/Ritsu", nullptr); // from elsewhere
    CHECK (vocals::follow (edit, vocals::movedWith (edit, "Q:\\Voices\\Teto", now.getChildFile ("Teto")), nullptr) == 2);
    CHECK (vocals::voicePathOf (*d.second) == "/home/me/voices/Ritsu");
}

TEST_CASE ("a clip with its own voice sings with it; the track's other clips keep the track's voice")
{
    TempFolder temp;
    const auto second = makeVoiceWithoutRa (temp.dir);
    auto d = makeDuet (4.0);
    auto& renderer = d.vocal->getRenderer();

    // Both clips with the track's voice: it has every sound.
    CHECK (vocals::updateRenderer (*d.track).isEmpty());
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    CHECK (renderer.getStatus().phrases == 2);
    CHECK (renderer.getStatus().missing.isEmpty());

    // The second clip sung by the second voice: only it lacks ら, so only that clip can miss it.
    vocals::setVoicePath (*d.second, second.getFullPathName(), nullptr);
    CHECK (vocals::voicePathOf (*d.second) == second.getFullPathName());
    CHECK (vocals::voicePathOf (*d.first).isEmpty());
    CHECK (vocals::sungVoicePathOf (*d.first, *d.vocal) == sharedTestVoicebank().getFullPathName());
    CHECK (vocals::updateRenderer (*d.track).isEmpty());
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    CHECK (renderer.getStatus().phrases == 2);
    CHECK (renderer.getStatus().missing.contains (juce::String::fromUTF8 ("ら")));

    // Every note still has its sounds for the editor, in both clips.
    CHECK (renderer.getPhonemes().size() == 6);

    // Both clips are heard in an export.
    const auto out = temp.dir.getChildFile ("duet.wav");
    REQUIRE (te::Renderer::renderToFile (d.song->getEdit(), out, false));
    double rate = 0;
    const auto audio = readAudio (out, &rate);
    CHECK (peakBetween (audio, rate, 1.1, 2.3) > 0.05f);
    CHECK (peakBetween (audio, rate, 4.1, 5.3) > 0.05f);
    CHECK (peakBetween (audio, rate, 2.9, 3.6) < 1.0e-3f);

    // Back to the track's voice: nothing missing again.
    vocals::setVoicePath (*d.second, {}, nullptr);
    CHECK (vocals::voicePathOf (*d.second).isEmpty());
    vocals::updateRenderer (*d.track);
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    CHECK (renderer.getStatus().missing.isEmpty());
}

TEST_CASE ("a voice change splits a phrase: clips back to back with two voices are two phrases")
{
    TempFolder temp;
    const auto second = makeVoiceWithoutRa (temp.dir);
    auto d = makeDuet (2.5); // the second clip starts as the first one's last note ends
    auto& renderer = d.vocal->getRenderer();

    vocals::updateRenderer (*d.track);
    CHECK (renderer.getStatus().phrases == 1); // one voice: sung without a break

    vocals::setVoicePath (*d.second, second.getFullPathName(), nullptr);
    vocals::updateRenderer (*d.track);
    CHECK (renderer.getStatus().phrases == 2);

    // The same voice chosen as the clip's own is the track's voice: one phrase again.
    vocals::setVoicePath (*d.second, sharedTestVoicebank().getFullPathName(), nullptr);
    vocals::updateRenderer (*d.track);
    CHECK (renderer.getStatus().phrases == 1);
}

TEST_CASE ("a clip's voice that can't sing says so, named by its clip; the track's voice still sings")
{
    TempFolder temp;
    auto d = makeDuet (4.0);
    const auto empty = temp.dir.getChildFile ("Not a voice");
    REQUIRE (empty.createDirectory());

    vocals::setVoicePath (*d.second, empty.getFullPathName(), nullptr);
    std::map<juce::String, juce::String> errors;
    const auto message = vocals::updateRenderer (*d.track, &errors);
    CHECK (message.startsWith ("Clip \"Him\": "));
    CHECK (errors.count (empty.getFullPathName()) == 1);
    CHECK (errors.count (sharedTestVoicebank().getFullPathName()) == 0);
    CHECK (d.vocal->getRenderer().getStatus().phrases == 1); // the first clip's

    // A path written on another system isn't a folder here.
    vocals::setVoicePath (*d.second, "/Users/someone/Voices/Rei", nullptr);
#if JUCE_WINDOWS
    CHECK (vocals::folderOfVoicePath ("/Users/someone/Voices/Rei") == juce::File());
    CHECK (vocals::updateRenderer (*d.track).contains ("isn't at /Users/someone/Voices/Rei"));
#endif
}

TEST_CASE ("a clip's voice survives save and reopen")
{
    TempFolder temp;
    const auto second = makeVoiceWithoutRa (temp.dir);
    auto d = makeDuet (4.0);
    vocals::setVoicePath (*d.second, second.getFullPathName(), nullptr);

    const auto json = d.song->toJson();
    const auto& clips = json["tracks"][0]["clips"];
    CHECK_FALSE (clips[0].hasProperty ("voice"));
    CHECK (clips[1]["voice"].toString() == second.getFullPathName());

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), d.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());
    CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (json));

    // A voice that has gone away opens with a warning naming the clip.
    auto moved = json.clone();
    moved["tracks"][0]["clips"][1].getDynamicObject()->setProperty ("voice", temp.dir.getChildFile ("Gone").getFullPathName());
    warnings.clear();
    auto opened = Project::open (engine(), d.song->getBundle(), error, warnings, &moved);
    REQUIRE (opened != nullptr);
    CHECK (warnings.joinIntoString ("\n").contains ("clip Him on Duet"));
}
