#include "dsp/Dynamics.h"

#include <cmath>

namespace label
{

namespace
{
    juce::String db (float v)   { return juce::String (v, 1) + " dB"; }
    juce::String ms (float v)   { return juce::String (v, v < 10.0f ? 1 : 0) + " ms"; }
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
}

GateEffect::~GateEffect()
{
    notifyListenersOfDeletion();
}

void GateEffect::prepareProcessor (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
}

void GateEffect::resetProcessor()
{
    gain = 1.0f;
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

    for (int i = 0; i < samples; ++i)
    {
        float level = 0.0f;
        for (size_t ch = 0; ch < channels; ++ch)
            level = juce::jmax (level, std::abs (block.getSample ((int) ch, i)));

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

        for (size_t ch = 0; ch < channels; ++ch)
            block.setSample ((int) ch, i, block.getSample ((int) ch, i) * gain);
    }
}

//==============================================================================
const char* DeEsserEffect::xmlTypeName = "labelDeEsser";

void DeEsserEffect::HighPass::set (double rate, double frequency) noexcept
{
    const auto w0 = juce::MathConstants<double>::twoPi * frequency / rate;
    const auto alpha = std::sin (w0) / (2.0 * 0.7071);
    const auto c = std::cos (w0);
    const auto a0 = 1.0 + alpha;
    b0 = (float) ((1.0 + c) / 2.0 / a0);
    b1 = (float) (-(1.0 + c) / a0);
    b2 = b0;
    a1 = (float) (-2.0 * c / a0);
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
    for (auto& f : highPass)
        f.z1 = f.z2 = 0.0f;
    envelope = 0.0f;
}

void DeEsserEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto& block = context.getOutputBlock();
    const auto channels = juce::jmin (block.getNumChannels(), highPass.size());
    const auto samples = (int) block.getNumSamples();

    // Below Nyquist with room to spare, whatever the device's rate.
    const auto frequency = juce::jmin (valueOf (0), (float) (sampleRate * 0.45));
    if (frequency != coefficientsFor)
    {
        for (auto& f : highPass)
            f.set (sampleRate, frequency);
        coefficientsFor = frequency;
    }

    const auto threshold = valueOf (1);
    const auto range = valueOf (2);
    const auto attack = coefficient (1.0f, sampleRate);
    const auto release = coefficient (60.0f, sampleRate);
    std::array<float, 2> high {};

    for (int i = 0; i < samples; ++i)
    {
        // The part above the frequency, and how loud it is (both channels, linked).
        float level = 0.0f;
        for (size_t ch = 0; ch < channels; ++ch)
        {
            high[ch] = highPass[ch].run (block.getSample ((int) ch, i));
            level = juce::jmax (level, std::abs (high[ch]));
        }

        envelope = level + (envelope - level) * (level > envelope ? attack : release);

        // Over the threshold: turned down by the excess, at most by the range.
        const auto levelDb = juce::Decibels::gainToDecibels (envelope, -100.0f);
        const auto gain = levelDb > threshold ? juce::Decibels::decibelsToGain (juce::jmax (range, threshold - levelDb)) : 1.0f;

        // The rest plus the turned-down part (x - high is the rest exactly).
        for (size_t ch = 0; ch < channels; ++ch)
        {
            const auto x = block.getSample ((int) ch, i);
            block.setSample ((int) ch, i, (x - high[ch]) + high[ch] * gain);
        }
    }
}

//==============================================================================
const char* SaturationEffect::xmlTypeName = "labelSaturation";

SaturationEffect::SaturationEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "drive", "Drive", { 0.0f, 24.0f }, 6.0f, db },
          { "output", "Output", { -24.0f, 6.0f }, 0.0f, db },
      }),
      // 2x, with whole-sample latency (so the engine lines the track up exactly). Made here, so the
      // latency is known before the first block; its buffers are made in prepareProcessor.
      oversampling (std::make_unique<juce::dsp::Oversampling<float>> (2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true))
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
}

void SaturationEffect::resetProcessor()
{
    oversampling->reset();
}

void SaturationEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto up = oversampling->processSamplesUp (context.getInputBlock());

    // tanh(k x) / tanh(k): soft, and a full-scale peak stays full scale.
    const auto k = juce::Decibels::decibelsToGain (valueOf (0));
    const auto scale = juce::Decibels::decibelsToGain (valueOf (1)) / std::tanh (k);

    for (size_t ch = 0; ch < up.getNumChannels(); ++ch)
    {
        auto* data = up.getChannelPointer (ch);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
            data[i] = std::tanh (k * data[i]) * scale;
    }

    oversampling->processSamplesDown (context.getOutputBlock());
}

} // namespace label
