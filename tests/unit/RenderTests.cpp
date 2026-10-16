// Golden-style render test: what you hear must survive save + reopen exactly.
#include "TestHelpers.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::File render (te::Edit& edit, const juce::File& out)
    {
        out.deleteFile();
        REQUIRE (te::Renderer::renderToFile (edit, out, false));
        REQUIRE (out.existsAsFile());
        return out;
    }

    int firstNonSilentSample (const juce::AudioBuffer<float>& buffer)
    {
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                if (std::abs (buffer.getSample (ch, i)) > 1.0e-4f)
                    return i;

        return -1;
    }
}

TEST_CASE ("a song renders identically after save and reopen")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    const auto clips = song->importAudio ({ writeSine (temp.dir.getChildFile ("Low.wav"), 1.0, 110.0, 0.4f),
                                            writeSine (temp.dir.getChildFile ("High.wav"), 1.0, 880.0, 0.2f) },
                                          nullptr, tracktion::TimePosition::fromSeconds (0.5), errors);
    REQUIRE (clips.size() == 2);
    clips[1]->setStart (tracktion::TimePosition::fromSeconds (1.0), false, true);
    te::getAudioTracks (song->getEdit())[1]->getVolumePlugin()->setVolumeDb (-6.0f);

    REQUIRE (song->saveAs (temp.dir.getChildFile ("Render")).wasOk());
    double rate = 0;
    const auto before = readAudio (render (song->getEdit(), temp.dir.getChildFile ("before.wav")), &rate);

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings);
    REQUIRE (reopened != nullptr);
    const auto after = readAudio (render (reopened->getEdit(), temp.dir.getChildFile ("after.wav")));

    REQUIRE (before.getNumChannels() == after.getNumChannels());
    REQUIRE (before.getNumSamples() == after.getNumSamples());

    float maxDifference = 0;
    for (int ch = 0; ch < before.getNumChannels(); ++ch)
        for (int i = 0; i < before.getNumSamples(); ++i)
            maxDifference = std::max (maxDifference, std::abs (before.getSample (ch, i) - after.getSample (ch, i)));

    CHECK (maxDifference == 0.0f); // bit-identical

    SUBCASE ("and it is the song we built: silence until the first clip at 0.5 s")
    {
        const auto first = firstNonSilentSample (before);
        REQUIRE (first >= 0);
        CHECK (first / rate == doctest::Approx (0.5).epsilon (0.01));
        CHECK (before.getMagnitude (0, before.getNumSamples()) > 0.3f);
    }
}
