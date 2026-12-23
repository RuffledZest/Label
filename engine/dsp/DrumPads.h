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
    double start = 0, end = 0;  // the part of the file it plays, in seconds (end 0: to the file's end)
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

/** Tells the sound of one pad from another's: its file and the part of it. */
juce::String soundKey (const PadSettings&);

/** Reads a file for a pad, at `rate`, or the part of it from `start` to `end` seconds (0: to the end);
    null if it can't be read. A cut inside the file fades over 2 ms, the end's just past `end`: two
    parts that meet, played one after the other, are the file again. */
std::shared_ptr<const Sample> readSample (juce::AudioFormatManager&, const juce::File&, double rate, double start = 0, double end = 0);

/** `from` as it sounds the same at another rate (hits stay on their first frame). */
std::shared_ptr<const Sample> atRate (std::shared_ptr<const Sample> from, double fromRate, double rate);

} // namespace label::drums
