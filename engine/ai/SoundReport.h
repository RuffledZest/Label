#pragma once

#include <juce_core/juce_core.h>

/** What the assistant is told about how a rendered sound measures (the measure_sound tool): the
    file analyser's figures (te::analyseAudioFile) cut down to those a mix is judged by, with a line
    for each thing that is usually a fault. Plain numbers in, plain numbers out: LabelMCP has it too,
    without the audio engine. */
namespace label::ai
{

/** `analysis`: what te::analyseAudioFile returned, with levels, spectrum, stereo and spectrogram.
    `mix`: the whole song (its peaks and loudness are what listeners get), not one track of it. */
juce::var soundReport (const juce::var& analysis, bool mix);

} // namespace label::ai
