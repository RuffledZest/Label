// Pitch edits on audio clips (time and pitch step 6, part 3: docs/plan-time.md, daw/PitchEdits).
#include "TestHelpers.h"
#include "daw/AudioPitch.h"
#include "daw/ClipEdits.h"
#include "daw/PitchEdits.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 44100.0;

    /** A song with one track playing a 2 s A3 (220 Hz, harmonics) from 0. */
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::WaveAudioClip* clip = nullptr;
        juce::File recording;

        Song()
        {
            auto& edit = song->getEdit();
            auto* track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            juce::AudioBuffer<float> audio (1, (int) (2.0 * rate));
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                double v = 0.0;
                for (int h = 1; h <= 10; ++h)
                    v += std::sin (juce::MathConstants<double>::twoPi * 220.0 * h * i / rate) / h;
                audio.setSample (0, i, (float) (0.2 * v));
            }
            recording = song->getAudioFolder().getChildFile ("sung.wav");
            recording.getParentDirectory().createDirectory();
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> stream (recording.createOutputStream().release());
                auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
                REQUIRE (writer != nullptr);
                writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            }
            const tracktion::TimeRange range { {}, tracktion::TimePosition::fromSeconds (2.0) };
            clip = track->insertWaveClip ("Sung", recording, { range, {} }, false).get();
            REQUIRE (clip != nullptr);
            playAsRecorded (*clip, range);
        }

        juce::File source() const { return clip->getSourceFileReference().getFile(); }
        juce::File bundle() const { return song->getBundle(); }
        auto& undo() { return song->getEdit().getUndoManager(); }
        auto& formats() { return engine().getAudioFileFormatManager().readFormatManager; }

        /** Sets the edits as one undo step, syncs, and renders the copy if one is needed. */
        void edit (const std::vector<pitchedits::Shift>& edits)
        {
            undo().beginNewTransaction();
            REQUIRE (pitchedits::checkEdits (*clip, edits).isEmpty());
            pitchedits::setEdits (*clip, edits, &undo());
            settle();
        }

        /** Syncs; renders the copy it asks for and syncs again. */
        void settle()
        {
            if (const auto needed = pitchedits::sync (*clip, bundle()); needed != juce::File())
            {
                REQUIRE (pitchedits::renderTo (pitchedits::originalOf (*clip), pitchedits::editsOf (*clip), needed, formats()));
                CHECK (pitchedits::sync (*clip, bundle()) == juce::File());
            }
        }
    };
}

TEST_CASE ("pitch edits: a clip plays a corrected copy of its recording, kept in the song's pitch folder")
{
    Song s;
    CHECK (pitchedits::editsOf (*s.clip).empty());
    CHECK (pitchedits::sync (*s.clip, s.bundle()) == juce::File()); // nothing to do

    s.undo().beginNewTransaction();
    pitchedits::setEdits (*s.clip, { { 0.5, 1.5, 2.0 } }, &s.undo());
    // Until the copy exists the clip plays the recording, and the copy to make is named.
    const auto needed = pitchedits::sync (*s.clip, s.bundle());
    CHECK (needed.isAChildOf (pitchedits::folderIn (s.bundle())));
    CHECK_FALSE (needed.existsAsFile());
    CHECK (s.source() == s.recording);
    CHECK (pitchedits::originalOf (*s.clip) == s.recording);

    REQUIRE (pitchedits::renderTo (s.recording, pitchedits::editsOf (*s.clip), needed, s.formats()));
    CHECK (pitchedits::sync (*s.clip, s.bundle()) == juce::File());
    CHECK (s.source() == needed);
    CHECK (pitchedits::originalOf (*s.clip) == s.recording);

    // The copy: as long as the recording, a whole tone up from 0.5 to 1.5 s, as it was elsewhere.
    double copyRate = 0.0;
    const auto copy = readAudio (needed, &copyRate);
    CHECK (copyRate == rate);
    CHECK (copy.getNumSamples() == (int) (2.0 * rate));
    const auto hz = audiopitch::track (copy.getReadPointer (0), copy.getNumSamples(), rate);
    CHECK (std::abs (audiopitch::midiOf (hz[200]) - 59.0) * 100.0 <= 10.0); // 1.0 s
    CHECK (std::abs (audiopitch::midiOf (hz[40]) - 57.0) * 100.0 <= 5.0);   // 0.2 s
}

TEST_CASE ("pitch edits: comparing plays the recording, and still asks for a copy edits need")
{
    Song s;
    s.edit ({ { 0.5, 1.5, 2.0 } });
    const auto first = s.source();
    REQUIRE (first != s.recording);

    // Compare: the recording; nothing to make (its copy exists).
    CHECK (pitchedits::sync (*s.clip, s.bundle(), true) == juce::File());
    CHECK (s.source() == s.recording);

    // Edited while comparing: it keeps playing the recording, and the new copy is asked for.
    s.undo().beginNewTransaction();
    pitchedits::setEdits (*s.clip, { { 0.5, 1.5, -1.0 } }, &s.undo());
    const auto needed = pitchedits::sync (*s.clip, s.bundle(), true);
    CHECK (needed != juce::File());
    CHECK (needed != first);
    CHECK (s.source() == s.recording);
    REQUIRE (pitchedits::renderTo (s.recording, pitchedits::editsOf (*s.clip), needed, s.formats()));
    CHECK (pitchedits::sync (*s.clip, s.bundle(), true) == juce::File());
    CHECK (s.source() == s.recording);

    // Compare off: the new copy plays at once.
    CHECK (pitchedits::sync (*s.clip, s.bundle()) == juce::File());
    CHECK (s.source() == needed);
}

TEST_CASE ("pitch edits: undo and redo go between the copies and the recording, rendering nothing again")
{
    Song s;
    s.edit ({ { 0.5, 1.5, 2.0 } });
    const auto first = s.source();
    s.edit ({ { 0.5, 1.5, -1.0 } });
    const auto second = s.source();
    CHECK (first != second);
    CHECK (first.isAChildOf (pitchedits::folderIn (s.bundle())));

    s.undo().undo();
    CHECK (pitchedits::sync (*s.clip, s.bundle()) == juce::File()); // the first copy is still there
    CHECK (s.source() == first);

    s.undo().undo(); // the first edit: back to the recording
    CHECK (pitchedits::sync (*s.clip, s.bundle()) == juce::File());
    CHECK (s.source() == s.recording);
    CHECK (pitchedits::editsOf (*s.clip).empty());

    s.undo().redo();
    CHECK (pitchedits::sync (*s.clip, s.bundle()) == juce::File());
    CHECK (s.source() == first);
    CHECK (pitchedits::originalOf (*s.clip) == s.recording);

    // Edits back to nothing (all 0 semitones) are no edits.
    s.edit ({ { 0.5, 1.5, 0.0 } });
    CHECK (pitchedits::editsOf (*s.clip).empty());
    CHECK (s.source() == s.recording);
}

TEST_CASE ("pitch edits: what's refused")
{
    Song s;
    using pitchedits::checkEdits;
    CHECK (checkEdits (*s.clip, {}).isEmpty());
    CHECK (checkEdits (*s.clip, { { 0.1, 0.5, 1.0 }, { 0.5, 1.0, -1.0 } }).isEmpty()); // touching is fine
    CHECK (checkEdits (*s.clip, { { 0.1, 0.6, 1.0 }, { 0.5, 1.0, -1.0 } }).contains ("overlap"));
    CHECK (checkEdits (*s.clip, { { 1.5, 2.5, 1.0 } }).contains ("inside")); // past the 2 s recording
    CHECK (checkEdits (*s.clip, { { 1.5, 2.005, 1.0 } }).isEmpty()); // a note found to the end: a frame over
    CHECK (checkEdits (*s.clip, { { 1.5, 2.02, 1.0 } }).contains ("inside"));
    CHECK (checkEdits (*s.clip, { { -0.1, 0.5, 1.0 } }).contains ("inside"));
    CHECK (checkEdits (*s.clip, { { 0.5, 0.505, 1.0 } }).contains ("at least 10 ms"));
    CHECK (checkEdits (*s.clip, { { 0.5, 1.0, 24.5 } }).contains ("24 semitones"));
    CHECK (checkEdits (*s.clip, { { 0.5, 1.0, 0.0, 1.0 } }).isEmpty()); // flattening alone
    CHECK (checkEdits (*s.clip, { { 0.5, 1.0, 0.0, 1.5 } }).contains ("0 to 1"));
    CHECK (checkEdits (*s.clip, { { 0.5, 1.0, 0.0, -0.5 } }).contains ("0 to 1"));
    s.clip->setIsReversed (true);
    CHECK (checkEdits (*s.clip, { { 0.5, 1.0, 1.0 } }).contains ("reversed"));
}

TEST_CASE ("pitch edits: Save As takes the original and the copies along; a song opened again finds its copy")
{
    Song s;
    s.edit ({ { 0.2, 0.8, 3.0 } });
    const auto copyName = s.source().getFileName();

    TempFolder elsewhere;
    const auto saved = elsewhere.dir.getChildFile ("Moved.label");
    REQUIRE (s.song->saveAs (saved).wasOk());
    const auto bundle = s.song->getBundle();
    CHECK (pitchedits::originalOf (*s.clip).isAChildOf (bundle));
    CHECK (pitchedits::originalOf (*s.clip).existsAsFile());
    CHECK (s.source() == pitchedits::folderIn (bundle).getChildFile (copyName));
    CHECK (s.source().existsAsFile());

    // The saved song stores the original and the edits, never the copy.
    const auto json = juce::JSON::parse (bundle.getChildFile ("project.json"));
    const auto clipJson = json["tracks"][0]["clips"][0];
    CHECK (clipJson["source"].toString() == "audio/sung.wav");
    REQUIRE (clipJson["pitchEdits"].isArray());
    CHECK ((double) clipJson["pitchEdits"][0][2] == 3.0);

    // Opened again: the edits are back and the copy plays at once (it's in the bundle).
    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), bundle, error, warnings);
    REQUIRE (reopened != nullptr);
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    CHECK (pitchedits::editsOf (*clip).size() == 1);
    CHECK (pitchedits::sync (*clip, bundle) == juce::File());
    CHECK (clip->getSourceFileReference().getFile().getFileName() == copyName);
    CHECK (pitchedits::originalOf (*clip) == bundle.getChildFile ("audio").getChildFile ("sung.wav"));
}

TEST_CASE ("pitch edits: a song opened without its copies plays the recording until they're made again")
{
    Song s;
    s.edit ({ { 0.2, 0.8, 3.0 } });
    TempFolder elsewhere;
    const auto saved = elsewhere.dir.getChildFile ("NoCopies.label");
    REQUIRE (s.song->saveAs (saved).wasOk());
    const auto bundle = s.song->getBundle();
    REQUIRE (pitchedits::folderIn (bundle).deleteRecursively());

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), bundle, error, warnings);
    REQUIRE (reopened != nullptr);
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    const auto needed = pitchedits::sync (*clip, bundle);
    CHECK (needed != juce::File());
    CHECK (clip->getSourceFileReference().getFile() == bundle.getChildFile ("audio").getChildFile ("sung.wav"));
}

TEST_CASE ("pitch edits: a song opened while its recording is missing keeps its edits for when it's back")
{
    Song s;
    s.edit ({ { 0.2, 0.8, 3.0 } });
    TempFolder elsewhere;
    REQUIRE (s.song->saveAs (elsewhere.dir.getChildFile ("Missing.label")).wasOk());
    const auto bundle = s.song->getBundle();
    const auto recording = bundle.getChildFile ("audio").getChildFile ("sung.wav");
    const auto away = elsewhere.dir.getChildFile ("away.wav");
    REQUIRE (recording.moveFileTo (away));

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), bundle, error, warnings);
    REQUIRE (reopened != nullptr);
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    INFO (warnings.joinIntoString (" | "));
    CHECK (pitchedits::editsOf (*clip).size() == 1);

    // Saved again, the edits are still there.
    REQUIRE (reopened->save().wasOk());
    const auto json = juce::JSON::parse (bundle.getChildFile ("project.json"));
    CHECK (json["tracks"][0]["clips"][0]["pitchEdits"].isArray());
    REQUIRE (away.moveFileTo (recording));
}

TEST_CASE ("pitch edits: copies nothing refers to any more go when the song opens; the ones in use stay")
{
    Song s;
    TempFolder elsewhere;
    REQUIRE (s.song->saveAs (elsewhere.dir.getChildFile ("Clean.label")).wasOk());
    s.edit ({ { 0.2, 0.8, 1.0 } });
    const auto stale = s.source();
    s.edit ({ { 0.2, 0.8, 2.0 } });
    const auto current = s.source();
    REQUIRE (stale.existsAsFile());
    REQUIRE (stale.isAChildOf (s.song->getBundle()));
    REQUIRE (s.song->save().wasOk());

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings);
    REQUIRE (reopened != nullptr);
    CHECK_FALSE (stale.existsAsFile());
    CHECK (current.existsAsFile());
}

TEST_CASE ("pitch edits: drift flattening is an edit of its own, rendered, saved and named apart")
{
    Song s;
    // Moving nothing but flattening is kept (an edit that does nothing at all is dropped).
    s.undo().beginNewTransaction();
    pitchedits::setEdits (*s.clip, { { 0.2, 0.8, 0.0, 0.0 } }, &s.undo());
    CHECK (pitchedits::editsOf (*s.clip).empty());

    s.edit ({ { 0.2, 0.8, 0.0, 0.75 } });
    const auto edits = pitchedits::editsOf (*s.clip);
    REQUIRE (edits.size() == 1);
    CHECK (edits[0].drift == 0.75);
    CHECK (s.source().isAChildOf (pitchedits::folderIn (s.bundle()))); // its copy was made and plays

    // Copies are named by the drift too; an edit without drift keeps the name it had before.
    const auto moved = pitchedits::copyFor (s.recording, { { 0.2, 0.8, 1.0 } }, s.bundle());
    CHECK (moved != pitchedits::copyFor (s.recording, { { 0.2, 0.8, 1.0, 0.5 } }, s.bundle()));
    CHECK (pitchedits::copyFor (s.recording, { { 0.2, 0.8, 1.0, 0.5 } }, s.bundle())
           != pitchedits::copyFor (s.recording, { { 0.2, 0.8, 1.0, 1.0 } }, s.bundle()));
    CHECK (moved == pitchedits::copyFor (s.recording, { { 0.2, 0.8, 1.0, 0.0 } }, s.bundle()));

    // The steady tone sounds as it was (nothing to flatten in it).
    const auto copy = readAudio (s.source());
    const auto hz = audiopitch::track (copy.getReadPointer (0), copy.getNumSamples(), rate);
    CHECK (std::abs (audiopitch::midiOf (hz[100]) - 57.0) * 100.0 <= 5.0); // 0.5 s

    // Saved as a fourth value; three values (and no drift) when there's none; opened again.
    s.edit ({ { 0.2, 0.8, 2.0, 0.75 }, { 1.0, 1.5, 1.0 } });
    TempFolder elsewhere;
    REQUIRE (s.song->saveAs (elsewhere.dir.getChildFile ("Drift.label")).wasOk());
    const auto bundle = s.song->getBundle();
    const auto json = juce::JSON::parse (bundle.getChildFile ("project.json"));
    const auto list = json["tracks"][0]["clips"][0]["pitchEdits"];
    REQUIRE (list.size() == 2);
    CHECK (list[0].size() == 4);
    CHECK ((double) list[0][3] == 0.75);
    CHECK (list[1].size() == 3);

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), bundle, error, warnings);
    REQUIRE (reopened != nullptr);
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    const auto back = pitchedits::editsOf (*clip);
    REQUIRE (back.size() == 2);
    CHECK (back[0].drift == 0.75);
    CHECK (back[1].drift == 0.0);
    CHECK (pitchedits::sync (*clip, bundle) == juce::File()); // its copy came along
}
