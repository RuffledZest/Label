// The stand-in tone for notes played live on a vocal track (vocal/core/LiveTone): sounds while a
// note is held, fades out after (no click), eight voices (the oldest gives way), and only MIDI
// from the inputs counts as live. The real path, a vocal track played and recorded from musical
// typing, is tests/e2e/vocal-live-test.mjs.
#include "TestHelpers.h"
#include "vocal/core/LiveTone.h"

using label::vocal::LiveTone;

namespace
{
    constexpr double rate = 48000.0;

    /** Peak of the next block (stereo). */
    float block (LiveTone& tone, int samples = 4800)
    {
        juce::AudioBuffer<float> buffer (2, samples);
        buffer.clear();
        tone.render (buffer, 0, samples, rate);
        CHECK (buffer.getMagnitude (0, 0, samples) == doctest::Approx (buffer.getMagnitude (1, 0, samples)));
        return buffer.getMagnitude (0, 0, samples);
    }
}

TEST_CASE ("Live tone: silent until a note, sounds while held, fades out after it's let go")
{
    LiveTone tone;
    CHECK (block (tone) == 0.0f);
    CHECK (tone.sounding() == 0);

    tone.noteOn (60, 1.0f);
    const auto held = block (tone);
    CHECK (held > 0.05f);
    CHECK (held < 0.3f);   // a soft tone
    CHECK (tone.sounding() == 1);

    tone.noteOff (60);
    // After letting go, 20 ms windows (several periods each, so the wave's phase doesn't matter):
    // still sounding, and falling.
    const auto first = block (tone, 960), second = block (tone, 960), third = block (tone, 960);
    CHECK (first > 0.01f);
    CHECK (first > second);
    CHECK (second > third);

    block (tone, 9600);   // 80 ms release done
    CHECK (block (tone) == 0.0f);
    CHECK (tone.sounding() == 0);
}

TEST_CASE ("Live tone: no click when a note starts (it rises over 15 ms)")
{
    LiveTone tone;
    tone.noteOn (69, 1.0f);
    juce::AudioBuffer<float> start (1, 960);
    start.clear();
    tone.render (start, 0, 960, rate);
    CHECK (start.getMagnitude (0, 0, 24) < 0.01f);                                    // 0.5 ms in
    CHECK (start.getMagnitude (0, 0, 24) * 5 < start.getMagnitude (0, 720, 240));    // full by 15 ms
}

TEST_CASE ("Live tone: softer notes are quieter; eight at once, the oldest gives way to a ninth")
{
    LiveTone loud, soft;
    loud.noteOn (60, 1.0f);
    soft.noteOn (60, 0.1f);
    CHECK (block (soft) < block (loud));

    LiveTone chord;
    for (int i = 0; i < 9; ++i)
        chord.noteOn (60 + i, 0.8f);
    CHECK (chord.sounding() == LiveTone::voiceCount);

    chord.allNotesOff();
    block (chord, 9600);
    CHECK (chord.sounding() == 0);
}

TEST_CASE ("Live tone: the same note again restarts it instead of taking a second voice")
{
    LiveTone tone;
    tone.noteOn (64, 0.8f);
    tone.noteOn (64, 0.8f);
    CHECK (tone.sounding() == 1);
}

TEST_CASE ("Live tone: only the MIDI inputs' sources count as live")
{
    LiveTone::setLiveSources ({ 7, 12 });
    CHECK (LiveTone::isLiveSource (7));
    CHECK (LiveTone::isLiveSource (12));
    CHECK_FALSE (LiveTone::isLiveSource (8));   // a clip's notes
    CHECK_FALSE (LiveTone::isLiveSource (0));

    LiveTone::setLiveSources ({});
    CHECK_FALSE (LiveTone::isLiveSource (7));
}
