// Vocal tracks in a song: the VocalPlugin, the render cache, saving and opening.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Sends.h"
#include "daw/Vocals.h"

using namespace label;
using namespace label::test;

namespace
{
    struct VocalSong
    {
        std::unique_ptr<Project> song;
        te::AudioTrack* track = nullptr;
        te::MidiClip* clip = nullptr;
        VocalPlugin* vocal = nullptr;
    };

    /** A vocal track singing さ く ら (A4 B4 C5, half a beat... one beat each at 120 bpm) from 1 s. */
    VocalSong makeVocalSong()
    {
        VocalSong s;
        s.song = Project::createUntitled (engine());
        auto& edit = s.song->getEdit();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        s.track = track.get();
        s.track->setName ("Vocal 1");
        instruments::setKind (*s.track, "vocal");

        auto plugin = vocals::create (edit);
        REQUIRE (plugin != nullptr);
        s.track->pluginList.insertPlugin (plugin, 0, nullptr);
        s.vocal = vocals::pluginOf (*s.track);
        REQUIRE (s.vocal != nullptr);
        s.vocal->setVoiceFolder (sharedTestVoicebank(), nullptr);

        auto clip = s.track->insertMIDIClip ("Verse", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
        REQUIRE (clip != nullptr);
        s.clip = clip.get();

        const char* lyrics[] { "さ", "く", "ら" };
        int pitch[] { 69, 71, 72 };

        for (int i = 0; i < 3; ++i)
        {
            auto* note = s.clip->getSequence().addNote (pitch[i], tracktion::BeatPosition::fromBeats (i), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            REQUIRE (note != nullptr);
            vocals::setLyric (*note, juce::String::fromUTF8 (lyrics[i]), nullptr);
        }

        return s;
    }

    float peakBetween (const juce::AudioBuffer<float>& audio, double rate, double from, double to)
    {
        const auto first = juce::jlimit (0, audio.getNumSamples(), (int) (from * rate));
        const auto last = juce::jlimit (first, audio.getNumSamples(), (int) (to * rate));
        return last > first ? audio.getMagnitude (0, first, last - first) : 0.0f;
    }
}

TEST_CASE ("a vocal track's notes reach the renderer in seconds, with lyrics")
{
    auto s = makeVocalSong();
    const auto notes = vocals::notesOf (*s.track);

    REQUIRE (notes.size() == 3);
    CHECK (notes[0].start == doctest::Approx (1.0));
    CHECK (notes[0].end == doctest::Approx (1.5)); // one beat at 120 bpm
    CHECK (notes[2].pitch == 72);
    CHECK (notes[1].lyric == juce::String::fromUTF8 ("く"));
    CHECK (notes[0].velocity == doctest::Approx (1.0));

    // The voice plugin is the track's own, not a user effect.
    CHECK (instruments::userPlugins (*s.track).isEmpty());
}

TEST_CASE ("a vocal track sings where its notes are, after rendering")
{
    TempFolder temp;
    auto s = makeVocalSong();
    CHECK (vocals::updateRenderer (*s.track).isEmpty());

    auto& renderer = s.vocal->getRenderer();
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    CHECK (renderer.getStatus().phrases == 1);
    CHECK (renderer.getStatus().missing.isEmpty());

    const auto out = temp.dir.getChildFile ("vocal.wav");
    REQUIRE (te::Renderer::renderToFile (s.song->getEdit(), out, false));

    double rate = 0;
    const auto audio = readAudio (out, &rate);
    CHECK (peakBetween (audio, rate, 0.0, 0.8) < 1.0e-4f);  // silent before the phrase
    CHECK (peakBetween (audio, rate, 1.1, 2.4) > 0.05f);    // singing
    CHECK (peakBetween (audio, rate, 1.1, 2.4) < 1.0f);     // and not clipping
    CHECK (peakBetween (audio, rate, 2.8, 3.5) < 1.0e-3f);  // quiet after the last note
}

TEST_CASE ("a vocal track mixes like any track: fader, mute, effects and sends")
{
    TempFolder temp;
    auto s = makeVocalSong();
    auto& edit = s.song->getEdit();
    CHECK (vocals::updateRenderer (*s.track).isEmpty());
    REQUIRE (waitFor ([&] { return s.vocal->getRenderer().getStatus().isReady(); }, 30000));

    // Label's own exporter: it follows mute (Tracktion's renderToFile ignores it).
    int n = 0;
    const auto render = [&]
    {
        const auto out = temp.dir.getChildFile ("mix" + juce::String (++n) + ".wav");
        Exporter exporter;
        Exporter::Settings settings;
        settings.bitDepth = 32;
        bool done = false;
        exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File)
        {
            CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
            done = true;
        });
        REQUIRE (waitFor ([&] { return done; }, 30000));
        return readAudio (out);
    };
    const double rate = 48000.0;

    const auto full = render();
    const auto sung = peakBetween (full, rate, 1.1, 2.4);
    REQUIRE (sung > 0.05f);

    SUBCASE ("the fader turns it down")
    {
        s.track->getVolumePlugin()->setVolumeDb (-12.0f);
        CHECK (peakBetween (render(), rate, 1.1, 2.4) == doctest::Approx (sung * juce::Decibels::decibelsToGain (-12.0f)).epsilon (0.1));
    }

    SUBCASE ("mute silences it")
    {
        s.track->setMute (true);
        CHECK (peakBetween (render(), rate, 1.1, 2.4) < 1.0e-4f);
    }

    SUBCASE ("an effect after the voice processes it")
    {
        auto filter = effects::create (edit, "filter");
        REQUIRE (filter != nullptr);
        instruments::appendUserPlugin (*s.track, filter);
        CHECK (instruments::userPlugins (*s.track).size() == 1);
        CHECK (vocals::pluginOf (*s.track) == s.vocal); // the voice stays the track's source
        filter->getAutomatableParameterByID ("cutoff")->setParameter (200.0f, juce::sendNotificationSync);
        CHECK (peakBetween (render(), rate, 1.1, 2.4) < sung * 0.7f); // a voice through a 200 Hz low-pass
    }

    SUBCASE ("a send to a reverb bus rings on after the voice stops, and goes with mute")
    {
        CHECK (peakBetween (full, rate, 2.8, 3.5) < 1.0e-3f);
        auto bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        sends::makeBus (*bus, 0);
        instruments::appendUserPlugin (*bus, effects::create (edit, "reverb"));
        REQUIRE (sends::addSend (*s.track, 0, 0.0f) != nullptr);
        CHECK (peakBetween (render(), rate, 2.8, 3.5) > 1.0e-3f);

        s.track->setMute (true);
        const auto muted = render();
        CHECK (muted.getMagnitude (0, 0, muted.getNumSamples()) < 1.0e-4f);
    }
}

TEST_CASE ("the render cache reuses phrases: moving one renders nothing new")
{
    auto s = makeVocalSong();
    vocals::updateRenderer (*s.track);
    auto& renderer = s.vocal->getRenderer();
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));

    // Same notes, moved two seconds later: ready at once (no render needed).
    s.clip->setStart (tracktion::TimePosition::fromSeconds (3.0), false, true);
    vocals::updateRenderer (*s.track);
    CHECK (renderer.getStatus().isReady());

    // Change a lyric: that phrase renders again.
    vocals::setLyric (*s.clip->getSequence().getNotes()[1], juce::String::fromUTF8 ("ま"), nullptr);
    vocals::updateRenderer (*s.track);
    CHECK_FALSE (renderer.getStatus().isReady());
    CHECK (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
}

TEST_CASE ("vocal tracks, their voicebank and lyrics survive save and reopen")
{
    auto s = makeVocalSong();
    const auto json = s.song->toJson();
    CHECK ((int) json["version"] == format::currentVersion);

    const auto& t = json["tracks"][0];
    CHECK (t["kind"].toString() == "vocal");
    CHECK (t["voice"].toString() == sharedTestVoicebank().getFullPathName());
    CHECK (t["plugins"].size() == 0);
    CHECK (t["clips"][0]["notes"][2]["lyric"].toString() == juce::String::fromUTF8 ("ら"));

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());
    CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (json));

    auto* track = te::getAudioTracks (reopened->getEdit())[0];
    REQUIRE (vocals::pluginOf (*track) != nullptr);
    CHECK (vocals::pluginOf (*track)->getVoiceFolder() == sharedTestVoicebank());
}

TEST_CASE ("a song whose voicebank moved opens with a warning")
{
    auto s = makeVocalSong();
    auto json = s.song->toJson();
    json["tracks"][0].getDynamicObject()->setProperty ("voice", "C:/nowhere/at/all/voicebank");

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    REQUIRE (warnings.size() == 1);
    CHECK (warnings[0].contains ("voicebank"));

    // It renders nothing (and says why) instead of failing.
    auto* track = te::getAudioTracks (reopened->getEdit())[0];
    CHECK (vocals::updateRenderer (*track).isNotEmpty());
}

TEST_CASE ("a song from another system keeps its voicebank path when opened and saved here")
{
    // A path that isn't one on this system: a Mac's on Windows, a Windows one on macOS and Linux.
   #if JUCE_WINDOWS
    const juce::String foreign = "/Users/someone/Voices/Teto";
   #else
    const juce::String foreign = "C:/Voices/Teto";
   #endif
    REQUIRE_FALSE (juce::File::isAbsolutePath (foreign));

    auto s = makeVocalSong();
    auto json = s.song->toJson();
    json["tracks"][0].getDynamicObject()->setProperty ("voice", foreign);

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);

    // It says where the voice was, as the song has it, and sings nothing rather than guess.
    REQUIRE (warnings.size() == 1);
    CHECK (warnings[0].contains (foreign));
    auto* track = te::getAudioTracks (reopened->getEdit())[0];
    CHECK (vocals::pluginOf (*track)->getVoiceFolder() == juce::File());
    CHECK (vocals::updateRenderer (*track).isNotEmpty());

    // Saved here, the song still names the voice it had (it sings again on the system it came from).
    CHECK (reopened->toJson()["tracks"][0]["voice"].toString() == foreign);
}

TEST_CASE ("version 3 and 4 projects migrate to the current version unchanged")
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("format", format::formatName);
    o->setProperty ("version", 3);
    o->setProperty ("tracks", juce::Array<juce::var>());
    juce::var json (o);

    REQUIRE (format::migrate (json).wasOk());
    CHECK ((int) json["version"] == format::currentVersion);
    CHECK (json["tracks"].size() == 0);
}

//==============================================================================
// The Vocal Editor's data (M4)

TEST_CASE ("note expression and clip curves survive save and reopen")
{
    auto s = makeVocalSong();
    auto* first = s.clip->getSequence().getNotes()[0];
    vocals::setExpression (*first, { 0.5f, 6.5f, 0.1f, 0.2f }, nullptr);
    vocals::setCurve (*s.clip, vocal::Param::gender, { { 0.0, 0.25f }, { 2.0, -0.5f } }, nullptr);
    vocals::setCurve (*s.clip, vocal::Param::pitch, { { 1.0, 5000.0f } }, nullptr); // clamped to ±1200 cents
    s.vocal->setExpressionStrength (0.5f, nullptr);

    CHECK (vocals::expressionOf (*first) == vocal::NoteExpression { 0.5f, 6.5f, 0.1f, 0.2f });
    CHECK (vocals::expressionOf (*s.clip->getSequence().getNotes()[1]) == vocal::NoteExpression{}); // untouched: automatic
    CHECK (vocals::curveOf (*s.clip, vocal::Param::pitch)[0].second == 1200.0f);

    const auto json = s.song->toJson();
    const auto& t = json["tracks"][0];
    CHECK ((float) t["expression"] == 0.5f);
    CHECK ((float) t["clips"][0]["notes"][0]["vibratoRate"] == 6.5f);
    CHECK_FALSE (t["clips"][0]["notes"][1].hasProperty ("vibratoRate"));
    CHECK (t["clips"][0]["curves"]["gender"].size() == 4);

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (json));
}

TEST_CASE ("a clip's curves reach the renderer on the timeline, cut to the clip")
{
    auto s = makeVocalSong(); // the clip spans 1..3 s at 120 bpm (2 beats per second)

    // Beats from the clip's content start: beat 1 = 1.5 s. A point past the clip's end is cut.
    vocals::setCurve (*s.clip, vocal::Param::volume, { { 1.0, -6.0f }, { 2.0, -12.0f }, { 10.0, -12.0f } }, nullptr);
    const auto e = vocals::expressionOf (*s.track);
    const auto& volume = e[vocal::Param::volume];

    CHECK (volume.valueAt (1.5) == doctest::Approx (-6.0));
    CHECK (volume.valueAt (2.0) == doctest::Approx (-12.0));
    CHECK (volume.valueAt (2.9) == doctest::Approx (-12.0));
    CHECK (volume.valueAt (3.1) == 0.0f);   // after the clip
    CHECK (volume.valueAt (0.5) == 0.0f);   // before it
    CHECK (e[vocal::Param::pitch].isEmpty());
    CHECK (e.strength == 1.0f);

    // Moving the clip moves its curve.
    s.clip->setStart (tracktion::TimePosition::fromSeconds (5.0), false, true);
    CHECK (vocals::expressionOf (*s.track)[vocal::Param::volume].valueAt (5.5) == doctest::Approx (-6.0));
}

TEST_CASE ("drawing a curve renders again only the phrase it touches")
{
    auto s = makeVocalSong();
    auto& renderer = s.vocal->getRenderer();
    vocals::updateRenderer (*s.track);
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    const auto before = renderer.getStatus().generation;

    // A curve after the phrase has faded out changes nothing.
    vocals::setCurve (*s.clip, vocal::Param::tension, { { 3.5, 0.5f }, { 3.9, 0.5f } }, nullptr);
    vocals::updateRenderer (*s.track);
    CHECK (renderer.getStatus().isReady());

    // One over the notes renders the phrase again, and the editor's view changes.
    vocals::setCurve (*s.clip, vocal::Param::tension, { { 0.5, 0.5f }, { 2.0, 0.5f } }, nullptr);
    vocals::updateRenderer (*s.track);
    CHECK_FALSE (renderer.getStatus().isReady());
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    CHECK (renderer.getStatus().generation != before);
}

TEST_CASE ("the editor's view: pitch lines, waveform and phonemes of the rendered notes")
{
    auto s = makeVocalSong();
    auto& renderer = s.vocal->getRenderer();
    vocals::updateRenderer (*s.track);
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));

    const auto view = renderer.getView();
    const auto* f = static_cast<const float*> (view.getData());
    REQUIRE (view.getSize() > 4 * sizeof (float));
    CHECK (f[0] == 1.0f);                      // format version
    CHECK (f[1] == 1.0f);                      // one phrase
    CHECK (f[2] < 1.0f);                       // starts just before the first note (1 s)
    CHECK (f[2] > 0.8f);
    const auto frames = (size_t) f[3];
    CHECK (view.getSize() == (4 + frames * 4) * sizeof (float));

    // In the middle of く (B4, 1.5..2 s): base line at 71, and a waveform.
    const auto k = (size_t) ((1.75 - f[2]) / 0.005);
    CHECK (f[4 + k * 4] == doctest::Approx (71.0).epsilon (0.001));
    CHECK (f[4 + k * 4 + 3] > 0.05f);

    // Each note's sound, by its source (clip order, note order).
    const auto& phonemes = renderer.getPhonemes();
    REQUIRE (phonemes.size() == 3);
    CHECK (phonemes[1].alias == juce::String::fromUTF8 ("く"));
    const auto ref = vocals::sourceOf (*s.track, phonemes[1].source);
    CHECK (ref.clip == s.clip);
    CHECK (ref.index == 1);
}

TEST_CASE ("a vocal track auditions a sung note while stopped")
{
    auto s = makeVocalSong();
    auto& renderer = s.vocal->getRenderer();
    juce::String error;
    juce::SharedResourcePointer<vocal::VocalEngine> engineShared;
    auto bank = engineShared->getVoicebank (sharedTestVoicebank(), error);
    REQUIRE (bank != nullptr);

    renderer.audition (bank, 64, juce::String::fromUTF8 ("か"), 0.4);

    // Pull audio the way the plugin does while stopped, until the note arrives and ends.
    juce::AudioBuffer<float> block (2, 512);
    float loudest = 0;
    int blocks = 0;

    REQUIRE (waitFor ([&]
    {
        block.clear();
        renderer.renderAudition (48000.0, block, 0, block.getNumSamples());
        loudest = std::max (loudest, block.getMagnitude (0, 0, block.getNumSamples()));
        blocks += loudest > 0 ? 1 : 0;
        return blocks > 100; // ~1 s of audio after it started
    }, 10000));

    CHECK (loudest > 0.05f);

    // Played once: silent afterwards.
    block.clear();
    renderer.renderAudition (48000.0, block, 0, block.getNumSamples());
    CHECK (block.getMagnitude (0, 0, block.getNumSamples()) == 0.0f);
}

namespace
{
    /** Stands in for a voice: sings a steady 0.5 after `delayMs`, counting the calls and keeping
        the quality it was asked for. Slow (like DiffSinger) unless `quick`. */
    struct StandInSinger final : vocal::PhraseSinger
    {
        StandInSinger (int delay, bool isQuick) : delayMs (delay), quick (isQuick) {}

        juce::String identity() const override     { return "stand-in:" + juce::String (delayMs) + (quick ? ":quick" : ":slow"); }
        bool singsQuickly() const override         { return quick; }

        vocal::RenderedPhrase sing (const vocal::Phrase&, const vocal::Expression&, vocal::RenderQuality quality, juce::StringArray&,
                                    juce::String&, const std::atomic<bool>*) const override
        {
            ++*calls;
            *asked = quality;
            juce::Thread::sleep (delayMs);
            vocal::RenderedPhrase r;
            r.audio.setSize (1, (int) (0.6 * vocal::voiceSampleRate));
            for (int i = 0; i < r.audio.getNumSamples(); ++i)
                r.audio.setSample (0, i, 0.5f * juce::jmin (1.0f, (float) i / 220.0f, (float) (r.audio.getNumSamples() - i) / 220.0f)); // fades in and out over 5 ms, as sung phrases do
            return r;
        }

        int delayMs;
        bool quick;
        std::shared_ptr<std::atomic<int>> calls = std::make_shared<std::atomic<int>> (0);
        std::shared_ptr<std::atomic<vocal::RenderQuality>> asked = std::make_shared<std::atomic<vocal::RenderQuality>> (vocal::RenderQuality::full);
    };

    /** Plays an audition the way the plugin does while stopped, for `ms` (or until it ends, when
        `untilSilent`), and says how loud it got and how long after the start it was first heard. */
    struct Heard { float loudest = 0; int firstMs = -1; };

    Heard listen (vocal::TrackRenderer& renderer, int ms)
    {
        Heard heard;
        juce::AudioBuffer<float> block (1, 480); // 10 ms at 48 kHz
        const auto start = juce::Time::getMillisecondCounter();
        int pulledMs = 0;

        // Pull audio as fast as time passes (as an audio device would), whatever the loop's pace.
        waitFor ([&]
        {
            const auto now = (int) (juce::Time::getMillisecondCounter() - start);

            for (; pulledMs + 10 <= now; pulledMs += 10)
            {
                block.clear();
                renderer.renderAudition (48000.0, block, 0, block.getNumSamples());
                const auto level = block.getMagnitude (0, 0, block.getNumSamples());

                if (level > 0 && heard.firstMs < 0)
                    heard.firstMs = now; // when it was there to be heard (not when a catch-up pull reached it)

                heard.loudest = std::max (heard.loudest, level);
            }

            return now >= ms;
        }, ms + 1000);

        return heard;
    }
}

TEST_CASE ("a slow voice's audition: a tone while it sings, then kept for next time")
{
    auto s = makeVocalSong();
    auto& renderer = s.vocal->getRenderer();
    const auto singer = std::make_shared<StandInSinger> (800, false);
    const auto note = vocal::auditionPhrase (64, "a", 0.4);

    // Not ready after toneAfterMs: a soft tone (well under the voice's 0.5) plays instead, and
    // the voice, when it comes, isn't played over it.
    renderer.audition (singer, note);
    const auto first = listen (renderer, 1500);
    // Not before toneAfterMs (less the 10 ms blocks it's heard in). JUCE's timer thread can fire
    // a new timer early, and the tone came at 15-140 ms in some runs until it checked the clock.
    CHECK (first.firstMs >= vocal::TrackRenderer::toneAfterMs - 20);
    CHECK (first.firstMs < vocal::TrackRenderer::toneAfterMs + 400);
    CHECK (first.loudest > 0.05f);
    CHECK (first.loudest < 0.25f);
    CHECK (singer->calls->load() == 1);
    CHECK (singer->asked->load() == vocal::RenderQuality::audition);

    // The same note again: the voice plays at once, from what was kept, without singing again.
    renderer.audition (singer, note);
    const auto again = listen (renderer, 800); // to its end: a sound plays on until the next replaces it
    CHECK (again.firstMs >= 0);
    CHECK (again.firstMs < 150);
    CHECK (again.loudest == doctest::Approx (0.5f).epsilon (0.01));
    CHECK (singer->calls->load() == 1);

    // Another pitch isn't kept yet: tone again.
    renderer.audition (singer, vocal::auditionPhrase (66, "a", 0.4));
    CHECK (listen (renderer, 600).loudest < 0.25f);
}

TEST_CASE ("a quick voice's audition plays the voice, never a tone, and isn't kept")
{
    auto s = makeVocalSong();
    auto& renderer = s.vocal->getRenderer();
    const auto singer = std::make_shared<StandInSinger> (500, true);
    const auto note = vocal::auditionPhrase (64, "a", 0.4);

    renderer.audition (singer, note);
    const auto heard = listen (renderer, 1200);
    CHECK (heard.firstMs >= 450); // waited for the voice: no tone before it
    CHECK (heard.loudest == doctest::Approx (0.5f).epsilon (0.01));
    CHECK (singer->asked->load() == vocal::RenderQuality::full);

    renderer.audition (singer, note);
    listen (renderer, 800);
    CHECK (singer->calls->load() == 2); // sung again: UTAU renders are quick, nothing kept
}

namespace
{
    /** Sings a pure tone, whatever the notes: what playback adds to it can be measured. */
    class ToneSinger final : public vocal::PhraseSinger
    {
    public:
        explicit ToneSinger (double frequency) : hz (frequency) {}

        juce::String identity() const override    { return "tone " + juce::String (hz); }

        vocal::RenderedPhrase sing (const vocal::Phrase& phrase, const vocal::Expression&, vocal::RenderQuality,
                                    juce::StringArray&, juce::String&, const std::atomic<bool>*) const override
        {
            vocal::RenderedPhrase out;
            out.start = phrase.front().start;
            const auto samples = (int) ((phrase.back().end - out.start) * vocal::voiceSampleRate);
            out.audio.setSize (1, samples);
            for (int i = 0; i < samples; ++i)
                out.audio.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / vocal::voiceSampleRate));
            return out;
        }

    private:
        const double hz;
    };
}

TEST_CASE ("a voice plays as clean at the device's rate as it was sung")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        for (const auto hz : { 1000.0, 10000.0, 15000.0 })
        {
            CAPTURE (rate);
            CAPTURE (hz);
            vocal::TrackRenderer renderer;
            const auto start = 0.50001; // between two samples
            renderer.setScore ({ { std::make_shared<ToneSinger> (hz), { { start, start + 2.0, 60, "a", 1.0f } } } });
            REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 10000));

            // In blocks, as a device asks for it.
            juce::AudioBuffer<float> audio (1, (int) rate);
            audio.clear();
            for (int at = 0; at < audio.getNumSamples(); at += 441)
                renderer.render (1.0 + at / rate, rate, audio, at, juce::jmin (441, audio.getNumSamples() - at));

            double sum = 0;
            for (int i = 0; i < audio.getNumSamples(); ++i)
                sum += juce::square (audio.getSample (0, i) - 0.5 * std::sin (juce::MathConstants<double>::twoPi * hz * (1.0 + i / rate - start)));
            CHECK (juce::Decibels::gainToDecibels (std::sqrt (2.0 * sum / audio.getNumSamples()) / 0.5, -200.0) < -80.0);
        }
}
