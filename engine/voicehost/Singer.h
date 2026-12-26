#pragma once

#include "vocal/diffsinger/Voice.h"
#include "voicehost/Onnx.h"

#include <memory>

/** A DiffSinger voice singing a phrase, in the voice helper (M6 step 5).

    The chain, as DiffSinger voices expect it (docs/design-diffsinger.md section 2):

      notes -> phonemes (the voice's dictionary)                         vocal/diffsinger/Inputs
            -> duration model: how long each phoneme is, fitted so every vowel starts on its note
            -> the frame grid (silence either side, DiffSinger's rounding)
            -> pitch model: the natural pitch line (or plain steps without one), plus the pitch lane
            -> acoustic model: the voice, as a mel spectrogram
            -> vocoder: audio

    Each model gets only the inputs it asks for (voices differ: Adachi Rei DS has no variance
    model). An input a model needs that Label doesn't make yet is an error naming it, not a guess.
    Helper-only code. */
namespace label::voicehost
{

/** Quality against speed: the diffusion models refine noise in steps. Fewer is faster. */
struct Quality
{
    int acousticSteps = 20;
    int pitchSteps = 10;
    float depth = -1;   // how deep the acoustic model starts, 0..1; below 0: the voice's max_depth
};

struct Sung
{
    double start = 0;               // timeline seconds of the first sample (the padding before the phrase)
    double sampleRate = 44100;
    std::vector<float> audio;       // mono
    double frameSeconds = 0;        // the pitch line's frame
    std::vector<float> pitch;       // note numbers per frame from `start`: what is sung
    std::vector<float> basePitch;   // the line without the user's pitch lane (the "automatic line")

    struct Phone { std::string symbol; double start = 0, end = 0; int note = 0, word = 0; };
    std::vector<Phone> phones;      // timeline seconds; note: index in the phrase it's shown under;
                                    // word: the phrase index of its word's first note
    std::vector<std::pair<int, std::string>> unrecognised;

    struct Timing { double phonemes = 0, duration = 0, pitch = 0, acoustic = 0, vocoder = 0; } seconds;
};

class Singer final
{
public:
    Singer (std::shared_ptr<const vocal::diffsinger::Voice>, vocal::diffsinger::Vocoder, onnx::Runtime&);

    /** Sings one phrase (notes sung without a break). `speaker`: the voice colour, for a voice with
        several (ds::coloursOf; empty: the first). Throws std::runtime_error with a message. */
    Sung sing (const vocal::Phrase&, const vocal::Expression&, const Quality&, const std::string& speaker = {});

    const vocal::diffsinger::Voice& voice() const noexcept    { return *voiceData; }

private:
    std::shared_ptr<const vocal::diffsinger::Voice> voiceData;
    vocal::diffsinger::Vocoder vocoder;
    onnx::Runtime& runtime;
};

} // namespace label::voicehost
