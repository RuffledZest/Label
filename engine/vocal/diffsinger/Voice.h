#pragma once

#include "vocal/diffsinger/Inputs.h"

#include <juce_core/juce_core.h>

#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

/** Loading a DiffSinger voice from its folder (M6 step 3; docs/design-diffsinger.md section 1).

    A voice is a folder the user installed (Label never downloads one):

      character.yaml     name, author, image; "singer_type: diffsinger"
      dsconfig.yaml      the acoustic model's settings, phoneme list, optional dsdict.yaml
      dsdur/ dspitch/ dsvariance/   optional predictors, each with its own dsconfig.yaml,
                                    linguistic encoder, model, phoneme list and maybe dsdict.yaml
      dsvocoder/         optional bundled vocoder (vocoder.yaml + .onnx)

    Most voices name a vocoder instead of bundling one; the user installs it once in a vocoders
    folder (Preferences), and findVocoder looks for it there.

    Everything in the folder is untrusted: a file name may not point outside the folder (no "..",
    no absolute paths, no links), files are size-checked before they are read, and every number is
    range-checked. Problems become a VoiceError whose message can be shown to the user as it is.
    The models' own inputs and outputs are checked when they are first loaded (step 5). */
namespace label::vocal::diffsinger
{

struct VoiceError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

/** The audio settings a voice's models and its vocoder must agree on. */
struct MelSettings
{
    int sampleRate = 44100, hopSize = 512, winSize = 2048, fftSize = 2048, melBins = 128;
    double fmin = 40, fmax = 16000;
    std::string base = "10";      // "10" or "e"
    std::string scale = "slaney"; // "slaney" or "htk"

    double frameSeconds() const    { return (double) hopSize / (double) sampleRate; }
};

/** One folder's dsconfig.yaml (the voice's own, or a predictor's). Names follow the file. */
struct Config
{
    std::string phonemes = "phonemes.txt", languages, acoustic, vocoder, dur, durType, linguistic, pitch, variance;
    std::vector<std::string> speakers;
    int hiddenSize = 256;

    bool useKeyShiftEmbed = false, useSpeedEmbed = false, useEnergyEmbed = false, useBreathinessEmbed = false,
         useVoicingEmbed = false, useTensionEmbed = false;
    float keyShiftLow = 0, keyShiftHigh = 0; // augmentation_args.random_pitch_shifting.range, semitones

    bool useContinuousAcceleration = false, useVariableDepth = false, useLangId = false;
    double maxDepth = 0; // as written: steps out of 1000, or 0..1 with continuous acceleration

    bool predictDur = true, predictEnergy = true, predictBreathiness = true, predictVoicing = false,
         predictTension = false, useExpr = false, useNoteRest = false;

    MelSettings mel;
};

/** Reads a dsconfig.yaml's text. Throws VoiceError for values out of range. */
Config readConfig (const std::string& yamlText);

struct Speaker
{
    std::string name;
    juce::File embedding; // <name>.emb: hidden_size floats
};

/** One folder of models: the voice's root (acoustic) or a predictor (dsdur, dspitch, dsvariance). */
struct ModelFolder
{
    juce::File path;
    Config config;
    Dictionary dictionary;                   // this folder's phoneme list, with its own or the voice's dsdict
    std::map<std::string, int64_t> languages; // languages.json, for multi-language models
    std::vector<Speaker> speakers;
    juce::File linguistic;                   // predictors only
    juce::File model;                        // acoustic, dur, pitch or variance model
};

/** Which of a folder's speakers a voice colour is: the one of that name, else the one whose file has it
    (each folder of a voice has its own list, and may keep its files elsewhere: "embeds/soft"), else the first. */
size_t speakerNamed (const ModelFolder&, const std::string& name);

/** character.yaml's subbanks: a voice colour picks a speaker by its suffix. */
struct Subbank
{
    std::string color, suffix;
};

struct Voice
{
    juce::File folder;
    std::string name, author, image, web;
    ModelFolder acoustic;
    std::optional<ModelFolder> duration, pitch, variance;
    std::vector<Subbank> subbanks;
    /** The languages it names, by its own codes ("en", "ja", "zh"), sorted: those of a multi-language model,
        else those it has a dictionary for (dsdict-<language>.yaml). Empty when it names none. */
    std::vector<std::string> languages;

    /** The folder whose dictionary spells lyrics: the duration predictor's if there is one. */
    const ModelFolder& phonemizer() const    { return duration ? *duration : acoustic; }
};

/** One of the ways a voice with several speakers can sing ("soft", "power"). */
struct Colour
{
    std::string speaker;    // the acoustic model's name for it: what songs keep
    std::string name;       // for the user: character.yaml's, else the speaker's
};

/** A voice's colours, the first one (what it sings with unless told otherwise) first. Empty for a
    voice with one speaker or none: there is nothing to choose. */
std::vector<Colour> coloursOf (const Voice&);

/** True for a folder holding a DiffSinger voice: character.yaml says "singer_type: diffsinger",
    or (older voices) there is a dsconfig.yaml. */
bool isDiffSingerVoice (const juce::File& folder);

/** Loads a voice's settings, phoneme lists and dictionaries (not its models: step 5 loads those
    when a track first sings). `language` ("en", "ja", ...) picks dsdict-<language>.yaml over
    dsdict.yaml and the phoneme prefix of multi-language voices. Throws VoiceError. */
Voice loadVoice (const juce::File& folder, const std::string& language = {});

//==============================================================================
struct Vocoder
{
    juce::File folder;
    std::string name;
    juce::File model;
    MelSettings mel;
    bool pitchControllable = false;
};

/** Loads a vocoder folder (vocoder.yaml and its model). Throws VoiceError. */
Vocoder loadVocoder (const juce::File& folder);

/** The vocoder a voice sings through: its own dsvocoder/ folder, else the one its dsconfig.yaml
    names, from `vocodersFolder` (the folder set in Preferences). Throws VoiceError saying which
    vocoder to install when it isn't there. */
Vocoder findVocoder (const Voice&, const juce::File& vocodersFolder);

/** Why a voice can't sing through a vocoder (their audio settings differ), or empty if it can.
    Only mel_base may differ: the mel values are converted (section 2, step 7). */
std::string mismatch (const Voice&, const Vocoder&);

} // namespace label::vocal::diffsinger
