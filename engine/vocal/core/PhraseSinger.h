#pragma once

#include "vocal/utau/Synthesizer.h"

#include <memory>

namespace label::vocal
{

class VocalEngine;

/** How carefully a phrase is sung. DiffSinger's models refine noise in steps: draft takes fewer
    (quick to hear while editing), full takes all of them (exports), audition the fewest (one note
    heard while dragging it, Vocal Pro step 5). UTAU voices sing one way. In order: a better
    quality compares greater. */
enum class RenderQuality { audition, draft, full };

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

    /** False for a voice whose single note can take longer than a drag can wait (DiffSinger: the
        voice helper, maybe busy with a phrase): its auditions are cached and stand in a soft tone
        while they render (TrackRenderer::audition). */
    virtual bool singsQuickly() const    { return true; }

    /** Worker thread. For a voice whose phrases are worth keeping on disk (SungStore): what its sound
        comes from besides identity(), the files with their sizes and dates. Empty: not kept. */
    virtual juce::String madeFrom() const    { return {}; }
};

/** A UTAU voicebank: Label's own renderer (vocal/utau/Synthesizer). */
std::shared_ptr<const PhraseSinger> singUtau (std::shared_ptr<const Voicebank>, AnalysisCache&);

/** A DiffSinger voice, sung by the voice helper (voicehost). */
struct DiffSingerSettings
{
    juce::File voice;
    juce::String language = "ja";
    juce::File vocoders;            // the user's vocoders folder (a voice may bundle its own)
    juce::String speaker;           // the voice colour, for a voice with several (empty: the first)
    juce::File vocoder;             // the vocoder's folder it sings through, for madeFrom
};

/** Diffusion steps (acoustic, pitch and variance models) for each quality. */
constexpr int diffSingerSteps (RenderQuality q, bool acoustic)
{
    return q == RenderQuality::full ? (acoustic ? 20 : 10) : q == RenderQuality::draft ? (acoustic ? 6 : 4) : (acoustic ? 4 : 2);
}

std::shared_ptr<const PhraseSinger> singDiffSinger (VocalEngine&, DiffSingerSettings);

/** Who sings a voice folder's notes, the way a vocal track and the Label Vocal plugin both do it:
    a DiffSinger voice through the voice helper (lyrics as they are: it has a dictionary per
    language), a UTAU voicebank with its recordings (English lyrics in `notes` are turned into the
    sounds that sing them first: an English bank's own, a Japanese bank's nearest). `speaker` is a
    DiffSinger voice's colour. Null, and why in `error`, if the voice can't sing. */
std::shared_ptr<const PhraseSinger> singerFor (VocalEngine&, const juce::File& folder, const juce::String& language,
                                               std::vector<VocalNote>& notes, juce::String& error, const juce::String& speaker = {});

/** One note on its own, for an audition: at `pitch` for `seconds`, starting half a second in (room
    for its consonant before it). */
Phrase auditionPhrase (int pitch, const juce::String& lyric, double seconds);

/** A line sampled every `fromSeconds` resampled to one value per framePeriodMs (Label's grid). */
std::vector<float> toLabelFrames (const std::vector<float>& line, double fromSeconds, double lengthSeconds);

} // namespace label::vocal
