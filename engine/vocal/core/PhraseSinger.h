#pragma once

#include "vocal/utau/Synthesizer.h"

#include <memory>

namespace label::vocal
{

class VocalEngine;

/** How carefully a phrase is sung. DiffSinger's models refine noise in steps: draft takes fewer
    (quick to hear while editing), full takes all of them (exports). UTAU voices sing one way. */
enum class RenderQuality { draft, full };

/** Something that sings phrases into a track's render cache (TrackRenderer): a UTAU voicebank,
    rendered in Label, or a DiffSinger voice, rendered by the voice helper (M6 step 5). The cache,
    the audio thread and the Vocal Editor don't care which. */
class PhraseSinger
{
public:
    virtual ~PhraseSinger() = default;

    /** What identifies its sound in the cache's keys: the voice, its kind and its settings. */
    virtual juce::String identity() const = 0;

    /** Worker thread. Sings one phrase: mono audio at voiceSampleRate, the pitch lines per
        framePeriodMs, a phoneme per note. Lyrics it has no sound for go to `missing`; if it can't
        sing at all, why goes to `error` and the phrase stays silent. */
    virtual RenderedPhrase sing (const Phrase&, const Expression&, RenderQuality, juce::StringArray& missing,
                                 juce::String& error, const std::atomic<bool>* cancel) const = 0;
};

/** A UTAU voicebank: Label's own renderer (vocal/utau/Synthesizer). */
std::shared_ptr<const PhraseSinger> singUtau (std::shared_ptr<const Voicebank>, AnalysisCache&);

/** A DiffSinger voice, sung by the voice helper (voicehost). */
struct DiffSingerSettings
{
    juce::File voice;
    juce::String language = "ja";
    juce::File vocoders;            // the user's vocoders folder (a voice may bundle its own)
};

/** Diffusion steps (acoustic, pitch and variance models) for each quality. */
constexpr int diffSingerSteps (RenderQuality q, bool acoustic)  { return q == RenderQuality::full ? (acoustic ? 20 : 10) : (acoustic ? 6 : 4); }

std::shared_ptr<const PhraseSinger> singDiffSinger (VocalEngine&, DiffSingerSettings);

/** A line sampled every `fromSeconds` resampled to one value per framePeriodMs (Label's grid). */
std::vector<float> toLabelFrames (const std::vector<float>& line, double fromSeconds, double lengthSeconds);

} // namespace label::vocal
