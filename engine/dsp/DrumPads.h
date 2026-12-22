#pragma once

#include "dsp/DrumPlayer.h"

#include <juce_audio_formats/juce_audio_formats.h>

/** The drum sampler's sixteen pads as a song keeps them: which sound each plays and how. Kept as
    one property of the plugin, "pads": a JSON list naming only what differs from the standard kit
    ([{ "note": 38, "file": "audio/My Snare.wav", "gain": -3 }]). One property, so undo, presets and
    A/B treat a kit like any other setting. */
namespace label::drums
{

constexpr int firstNote = 36, numPads = 16;

struct PadSettings
{
    int note = 0;
    juce::String name;          // shown on the pad
    juce::String file;          // "audio/x.wav" inside the song (or a full path); empty: the standard sound
    float gainDb = 0;           // -48 ... 12
    float pan = 0;              // -1 ... 1
    float tune = 0;             // semitones, -24 ... 24
    float decay = 0;            // seconds to fall 60 dB, up to 10; 0: as recorded
    int choke = 0;              // 0 none, 1-8
    bool held = false;          // stops at the note's end (off: plays to its end)

    bool operator== (const PadSettings&) const;
};

using Pads = std::array<PadSettings, numPads>;

/** The standard kit's pad for a note (firstNote and up). */
PadSettings standardPad (int note);

/** The pads a "pads" property describes: anything missing, damaged or out of range is the standard
    kit's. */
Pads padsFrom (const juce::String& property);

/** The property for these pads; empty for the standard kit. */
juce::String toProperty (const Pads&);

/** Where a pad's file is, for a song in `bundle`. */
juce::File fileOf (const PadSettings&, const juce::File& bundle);

/** Pads longer than this are cut (with a short fade). */
constexpr double longestSeconds = 30.0;

/** Reads a file for a pad, at `rate`; null if it can't be read. */
std::shared_ptr<const Sample> readSample (juce::AudioFormatManager&, const juce::File&, double rate);

/** `from` as it sounds the same at another rate (hits stay on their first frame). */
std::shared_ptr<const Sample> atRate (std::shared_ptr<const Sample> from, double fromRate, double rate);

} // namespace label::drums
