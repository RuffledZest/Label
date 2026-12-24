// The demo song (engine/daw/DemoSong): it builds, and it sounds as a finished song should.
#include "TestHelpers.h"
#include "daw/DemoSong.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

TEST_CASE ("the demo song: every track has notes inside its clips, and it plays at a good level")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    demosong::build (*song);
    auto& edit = song->getEdit();

    const auto tracks = te::getAudioTracks (edit);
    REQUIRE (tracks.size() == 7); // six instruments and the reverb they share
    CHECK (markers::listOf (edit).size() == 4);

    for (auto* track : tracks)
    {
        if (instruments::kindOf (*track) == "bus")
            continue;
        CAPTURE (track->getName().toStdString());
        CHECK (track->getClips().size() > 0);
        for (auto* clip : track->getClips())
        {
            auto* midi = dynamic_cast<te::MidiClip*> (clip);
            REQUIRE (midi != nullptr);
            CHECK (midi->getSequence().getNumNotes() > 0);
            for (auto* note : midi->getSequence().getNotes())
                CHECK (note->getEndBeat().inBeats() <= clip->getLengthInBeats().inBeats() + 0.2);
        }
    }

    const auto out = temp.dir.getChildFile ("demo.wav");
    REQUIRE (te::Renderer::renderToFile (edit, out, false));
    double rate = 0;
    const auto audio = readAudio (out, &rate);
    const auto partDb = [&] (double fromBar, double toBar)
    {
        const auto at = [&] (double bar) { return juce::jlimit (0, audio.getNumSamples(), (int) (bar * 4 * 60.0 / 92.0 * rate)); };
        return juce::Decibels::gainToDecibels (audio.getRMSLevel (0, at (fromBar), at (toBar) - at (fromBar)));
    };
    const auto peak = juce::Decibels::gainToDecibels (audio.getMagnitude (0, audio.getNumSamples()));
    MESSAGE ("peak " << peak << ", intro " << partDb (0, 4) << ", verse " << partDb (4, 12) << ", chorus " << partDb (12, 20) << ", outro " << partDb (20, 24));
    CHECK (peak < -1.0f);                         // nothing clips
    CHECK (peak > -9.0f);
    CHECK (partDb (4, 12) > partDb (0, 4));       // it builds up
    CHECK (partDb (12, 20) > partDb (4, 12));
    CHECK (partDb (20, 24) < partDb (12, 20));    // and comes down
    CHECK (partDb (0, 4) > -36.0f);
}

TEST_CASE ("the demo song opens with nothing to undo, and nothing turns up a moment later")
{
    auto song = Project::createUntitled (engine());
    demosong::build (*song);
    (void) song->forgetHistory(); // at once, as the app does: before Tracktion has sorted the clips
    CHECK_FALSE (song->getEdit().getUndoManager().canUndo());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    CHECK_FALSE (song->getEdit().getUndoManager().canUndo());
}
