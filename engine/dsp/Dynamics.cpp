#include "dsp/Dynamics.h"

#include <cmath>

namespace label
{

namespace
{
    juce::String db (float v)   { return juce::String (v, 1) + " dB"; }
    juce::String ms (float v)   { return (v < 10.0f ? juce::String (v, 1) : juce::String (juce::roundToInt (v))) + " ms"; }
    juce::String khz (float v)  { return juce::String (v / 1000.0f, 1) + " kHz"; }

    /** A one-pole smoothing coefficient for a time in milliseconds (how much of the old value
        stays each sample). */
    float coefficient (float milliseconds, double sampleRate)
    {
        const auto samples = juce::jmax (1.0, milliseconds * 0.001 * sampleRate);
        return (float) std::exp (-1.0 / samples);
    }
}

//==============================================================================
const char* GateEffect::xmlTypeName = "labelGate";

GateEffect::GateEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "threshold", "Threshold", { -80.0f, 0.0f }, -40.0f, db },
          { "attack", "Attack", { 0.1f, 50.0f, 0.0f, 0.5f }, 1.0f, ms },
          { "hold", "Hold", { 0.0f, 500.0f, 0.0f, 0.5f }, 50.0f, ms },
          { "release", "Release", { 5.0f, 1000.0f, 0.0f, 0.5f }, 100.0f, ms },
          { "range", "Range", { -80.0f, 0.0f }, -80.0f, db },
      })
{
    listensToKey.referTo (state, te::IDs::sidechainTrigger, getUndoManager(), false);
}

GateEffect::~GateEffect()
{
    notifyListenersOfDeletion();
}

void GateEffect::getChannelNames (juce::StringArray* ins, juce::StringArray* outs)
{
    ModulationPlugin::getChannelNames (ins, outs);

    if (ins != nullptr)
    {
        ins->add (TRANS ("Key Left"));
        ins->add (TRANS ("Key Right"));
    }
}

void GateEffect::prepareProcessor (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
}

void GateEffect::resetProcessor()
{
    // Shut, as it is before any sound: a render starting in a quiet passage starts quiet.
    gain = juce::Decibels::decibelsToGain (valueOf (4), -80.0f);
    detector = 0.0f;
    holdLeft = 0;
    open = false;
}

void GateEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto& block = context.getOutputBlock();
    const auto channels = block.getNumChannels();
    const auto samples = (int) block.getNumSamples();

    const auto opensAt = juce::Decibels::decibelsToGain (valueOf (0));
    const auto closesAt = opensAt * juce::Decibels::decibelsToGain (-3.0f);
    const auto attack = coefficient (valueOf (1), sampleRate);
    const auto holdSamples = (int) (valueOf (2) * 0.001 * sampleRate);
    const auto release = coefficient (valueOf (3), sampleRate);
    const auto shut = juce::Decibels::decibelsToGain (valueOf (4), -80.0f);
    // The detector holds a peak and lets it fall over 20 ms: a low note's zero crossings (a 40 Hz
    // half cycle is 12 ms) don't read as quiet, so the gate doesn't chatter at short Hold times.
    const auto fall = coefficient (20.0f, sampleRate);

    // With a key, its sound opens the gate; the track's own is only turned up and down.
    const float* key[] = { keyChannel (0), keyChannel (1) };
    const bool keyed = listensToKey.get() && key[0] != nullptr && key[1] != nullptr;
    auto lowest = 1.0f;

    for (int i = 0; i < samples; ++i)
    {
        float peak = 0.0f;
        if (keyed)
            peak = juce::jmax (std::abs (key[0][i]), std::abs (key[1][i]));
        else
            for (size_t ch = 0; ch < channels; ++ch)
                peak = juce::jmax (peak, std::abs (block.getSample ((int) ch, i)));

        detector = juce::jmax (peak, detector * fall);
        const auto level = detector;

        if (level >= opensAt)
        {
            open = true;
            holdLeft = holdSamples;
        }
        else if (level < closesAt)
        {
            if (holdLeft > 0)
                --holdLeft;
            else
                open = false;
        }

        const auto target = open ? 1.0f : shut;
        gain = target + (gain - target) * (target > gain ? attack : release);

        lowest = juce::jmin (lowest, gain);

        for (size_t ch = 0; ch < channels; ++ch)
            block.setSample ((int) ch, i, block.getSample ((int) ch, i) * gain);
    }

    noteGain (lowest);
}

//==============================================================================
const char* DeEsserEffect::xmlTypeName = "labelDeEsser";

void DeEsserEffect::BandPass::set (double rate, double frequency) noexcept
{
    // Q 1: about an octave and a half between the -3 dB points, wide enough for an "s".
    const auto w0 = juce::MathConstants<double>::twoPi * frequency / rate;
    const auto alpha = std::sin (w0) / (2.0 * 1.0);
    const auto a0 = 1.0 + alpha;
    b0 = (float) (alpha / a0);
    b2 = -b0;
    a1 = (float) (-2.0 * std::cos (w0) / a0);
    a2 = (float) ((1.0 - alpha) / a0);
}

DeEsserEffect::DeEsserEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "frequency", "Frequency", { 2000.0f, 12000.0f, 0.0f, 0.5f }, 6000.0f, khz },
          { "threshold", "Threshold", { -60.0f, 0.0f }, -24.0f, db },
          { "range", "Range", { -24.0f, 0.0f }, -12.0f, db },
      })
{
}

DeEsserEffect::~DeEsserEffect()
{
    notifyListenersOfDeletion();
}

void DeEsserEffect::prepareProcessor (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    coefficientsFor = 0.0f; // set again on the next block
}

void DeEsserEffect::resetProcessor()
{
    for (auto& f : band)
        f.z1 = f.z2 = 0.0f;
    envelope = 0.0f;
}

void DeEsserEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto& block = context.getOutputBlock();
    const auto channels = juce::jmin (block.getNumChannels(), band.size());
    const auto samples = (int) block.getNumSamples();

    // Below Nyquist with room to spare, whatever the device's rate.
    const auto frequency = juce::jmin (valueOf (0), (float) (sampleRate * 0.45));
    if (frequency != coefficientsFor)
    {
        for (auto& f : band)
            f.set (sampleRate, frequency);
        coefficientsFor = frequency;
    }

    const auto threshold = valueOf (1);
    const auto range = valueOf (2);
    const auto attack = coefficient (1.0f, sampleRate);
    const auto release = coefficient (60.0f, sampleRate);
    std::array<float, 2> inBand {};
    auto lowest = 1.0f;

    for (int i = 0; i < samples; ++i)
    {
        // The band around the frequency, and how loud it is (both channels, linked).
        float level = 0.0f;
        for (size_t ch = 0; ch < channels; ++ch)
        {
            inBand[ch] = band[ch].run (block.getSample ((int) ch, i));
            level = juce::jmax (level, std::abs (inBand[ch]));
        }

        envelope = level + (envelope - level) * (level > envelope ? attack : release);

        // Over the threshold: turned down by the excess, at most by the range.
        const auto levelDb = juce::Decibels::gainToDecibels (envelope, -100.0f);
        const auto gain = levelDb > threshold ? juce::Decibels::decibelsToGain (juce::jmax (range, threshold - levelDb)) : 1.0f;

        lowest = juce::jmin (lowest, gain);

        // The sound minus part of the band: at the centre the band is turned down by exactly
        // the gain; far from it, nothing changes; with the gain at 1, nothing at all.
        for (size_t ch = 0; ch < channels; ++ch)
            block.setSample ((int) ch, i, block.getSample ((int) ch, i) - (1.0f - gain) * inBand[ch]);
    }

    noteGain (lowest);
}

//==============================================================================
const char* SaturationEffect::xmlTypeName = "labelSaturation";

SaturationEffect::SaturationEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "drive", "Drive", { 0.0f, 24.0f }, 6.0f, db },
          { "output", "Output", { -24.0f, 6.0f }, 0.0f, db },
      }),
      // 4x (two doublings), with whole-sample latency (so the engine lines the track up exactly). Made here,
      // so the latency is known before the first block; its buffers are made in prepareProcessor.
      oversampling (std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true))
{
}

SaturationEffect::~SaturationEffect()
{
    notifyListenersOfDeletion();
}

double SaturationEffect::getLatencySeconds()
{
    return oversampling->getLatencyInSamples() / sampleRate;
}

void SaturationEffect::prepareProcessor (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    oversampling->initProcessing (spec.maximumBlockSize);
    const auto rate = spec.sampleRate * (double) oversampling->getOversamplingFactor(); // stepped at the oversampled rate
    drive.reset (rate, 0.02);
    output.reset (rate, 0.02);
}

void SaturationEffect::resetProcessor()
{
    oversampling->reset();
    last = {};
    drive.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (valueOf (0)));
    output.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (valueOf (1)));
}

namespace
{
    /** ln (2 cosh (u)), without overflowing: what tanh is the slope of. */
    double lnCosh (double u)
    {
        const auto a = std::abs (u);
        return a + std::log1p (std::exp (-2.0 * a));
    }

    /** tanh's mean over the way from one sample to the next. The way between them holds the high
        harmonics that would fold back; taking the mean takes most of them out. */
    double meanTanh (double from, double to)
    {
        const auto way = to - from;
        return std::abs (way) < 1.0e-5 ? std::tanh (0.5 * (from + to)) : (lnCosh (to) - lnCosh (from)) / way;
    }
}

void SaturationEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto up = oversampling->processSamplesUp (context.getInputBlock());

    drive.setTargetValue (juce::Decibels::decibelsToGain (valueOf (0)));
    output.setTargetValue (juce::Decibels::decibelsToGain (valueOf (1)));

    // tanh(k x) / k: quiet sound passes at its level (tanh is straight near 0), loud sound is
    // rounded off, more so the higher the Drive (k).
    const auto channels = juce::jmin (up.getNumChannels(), last.size());

    for (size_t i = 0; i < up.getNumSamples(); ++i)
    {
        const auto k = (double) drive.getNextValue();
        const auto scale = output.getNextValue() / k;

        for (size_t ch = 0; ch < channels; ++ch)
        {
            auto* data = up.getChannelPointer (ch);
            const auto now = (double) data[i];
            data[i] = (float) (meanTanh (k * last[ch], k * now) * scale);
            last[ch] = now;
        }
    }

    oversampling->processSamplesDown (context.getOutputBlock());
}

} // namespace label
