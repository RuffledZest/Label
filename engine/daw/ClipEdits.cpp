#include "daw/ClipEdits.h"
#include "daw/ClipLoop.h"
#include "daw/ClipTempo.h"

namespace label::clipedits
{

namespace
{
    // The user's fade lengths (seconds). Tracktion's own fadeIn/fadeOut hold what plays.
    const juce::Identifier fadeInId ("labelFadeIn"), fadeOutId ("labelFadeOut");

    double length (const te::AudioClipBase& clip) { return clip.getPosition().getLength().inSeconds(); }

    void setIfDifferent (juce::ValueTree& state, const juce::Identifier& id, const juce::var& value, juce::UndoManager* um)
    {
        if (state.getProperty (id) != value)
            state.setProperty (id, value, um);
    }
}

std::optional<te::AudioFadeCurve::Type> curveNamed (const juce::String& name)
{
    if (name == "linear")  return te::AudioFadeCurve::linear;
    if (name == "convex")  return te::AudioFadeCurve::convex;
    if (name == "concave") return te::AudioFadeCurve::concave;
    if (name == "s")       return te::AudioFadeCurve::sCurve;
    return std::nullopt;
}

juce::String nameOf (te::AudioFadeCurve::Type type)
{
    switch (type)
    {
        case te::AudioFadeCurve::convex:  return "convex";
        case te::AudioFadeCurve::concave: return "concave";
        case te::AudioFadeCurve::sCurve:  return "s";
        case te::AudioFadeCurve::linear:
        default:                          return "linear";
    }
}

Fades fadesOf (const te::AudioClipBase& clip)
{
    Fades f;
    f.in = juce::jmax (0.0, (double) clip.state.getProperty (fadeInId, 0.0));
    f.out = juce::jmax (0.0, (double) clip.state.getProperty (fadeOutId, 0.0));

    // Shown as they play: a trim can leave the stored lengths longer than the clip.
    if (const auto len = length (clip); f.in + f.out > len && f.in + f.out > 0)
    {
        const auto scale = len / (f.in + f.out);
        f.in *= scale;
        f.out *= scale;
    }

    f.inCurve = clip.getFadeInType();
    f.outCurve = clip.getFadeOutType();
    return f;
}

void setFades (te::AudioClipBase& clip, Fades f, juce::UndoManager* um)
{
    const auto len = length (clip);
    f.in = juce::jlimit (0.0, len, f.in);
    f.out = juce::jlimit (0.0, len, f.out);

    if (f.in + f.out > len && len > 0)
    {
        const auto scale = len / (f.in + f.out);
        f.in *= scale;
        f.out *= scale;
    }

    auto& state = clip.state;
    setIfDifferent (state, fadeInId, f.in, um);
    setIfDifferent (state, fadeOutId, f.out, um);
    setIfDifferent (state, te::IDs::fadeInType, (int) f.inCurve, um);
    setIfDifferent (state, te::IDs::fadeOutType, (int) f.outCurve, um);
}

void setMuted (te::Clip& clip, bool muted, juce::UndoManager* um)
{
    if (muted)
        clip.state.setProperty (te::IDs::mute, true, um);
    else
        clip.state.removeProperty (te::IDs::mute, um);
}

void afterSplit (te::AudioClipBase& left, te::AudioClipBase& right, juce::UndoManager* um)
{
    // The right part is a copy of the whole clip: it starts at the cut.
    left.state.setProperty (fadeOutId, 0.0, um);
    right.state.setProperty (fadeInId, 0.0, um);
}

void sync (te::AudioClipBase& clip, Behaviour behaviour)
{
    const auto user = fadesOf (clip);
    const auto len = length (clip);

    // The edge fade can't take more than half the clip at either end.
    const auto edge = behaviour.edgeFades ? juce::jmin (edgeFadeSeconds, len / 2) : 0.0;

    // Derived, not the user's edit: no undo, so undoing a fade change doesn't need two steps.
    setIfDifferent (clip.state, te::IDs::fadeIn, juce::jmax (user.in, edge), nullptr);
    setIfDifferent (clip.state, te::IDs::fadeOut, juce::jmax (user.out, edge), nullptr);
    // A muted clip fades nothing: its neighbour plays on at full level.
    const auto silent = [&clip] (te::AudioClipBase::ClipDirection side) { auto* c = clip.getOverlappingClip (side); return c != nullptr && c->isMuted(); };
    const auto crossfade = behaviour.autoCrossfade && ! silent (te::AudioClipBase::ClipDirection::previous) && ! silent (te::AudioClipBase::ClipDirection::next);
    setIfDifferent (clip.state, te::IDs::autoCrossfade, crossfade, nullptr);
}

std::optional<double> peakDb (te::WaveAudioClip& clip)
{
    const auto file = clip.getOriginalFile();
    auto& formats = clip.edit.engine.getAudioFileFormatManager().readFormatManager;
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->sampleRate <= 0)
        return std::nullopt;

    // The part of the file the clip plays (a clip starts `offset` seconds into its file; one that
    // follows the tempo plays `speed` seconds of its file per second on the timeline).
    const auto position = clip.getPosition();
    const auto rate = reader->sampleRate * cliptempo::speedOf (clip);
    // One that repeats plays its pass.
    const auto first = cliploop::loops (clip) ? clip.getLoopStart().inSeconds() : position.getOffset().inSeconds();
    const auto length = cliploop::loops (clip) ? clip.getLoopLength().inSeconds() : position.getLength().inSeconds();
    const auto from = juce::jlimit ((juce::int64) 0, reader->lengthInSamples, (juce::int64) std::llround (first * rate));
    const auto count = juce::jlimit ((juce::int64) 0, reader->lengthInSamples - from, (juce::int64) std::llround (length * rate));

    // A reversed clip's offset counts from the file's end.
    const auto start = clip.getIsReversed() ? reader->lengthInSamples - from - count : from;

    if (count <= 0)
        return std::nullopt;

    const auto channels = (int) juce::jmax (1u, reader->numChannels);
    std::vector<juce::Range<float>> levels ((size_t) channels);
    reader->readMaxLevels (start, count, levels.data(), channels);

    float peak = 0;
    for (const auto& r : levels)
        peak = juce::jmax (peak, std::abs (r.getStart()), std::abs (r.getEnd()));

    if (peak <= 0)
        return std::nullopt;

    return juce::Decibels::gainToDecibels ((double) peak);
}

double normalizeGain (double peak, double targetDb)
{
    return juce::jlimit (-100.0, 24.0, targetDb - peak);
}

bool playbackCopiesReady (te::Edit& edit)
{
    auto& renders = edit.engine.getRenderManager();

    for (auto* track : te::getAudioTracks (edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && (wave->getIsReversed() || wave->usesTimeStretchedProxy())
                && wave->getOriginalFile().existsAsFile()) // a missing file gets no copy: it plays silence
                if (const auto copy = wave->getPlaybackFile(); ! copy.getFile().existsAsFile() || renders.isProxyBeingGenerated (copy))
                    return false;

    return true;
}

} // namespace label::clipedits
