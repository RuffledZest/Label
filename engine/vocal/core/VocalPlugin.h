#pragma once

#include "vocal/core/LiveTone.h"
#include "vocal/core/VocalRenderer.h"
#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** The sound source of a Vocal track: plays the track's rendered voice in time with the
    song. It sits where an instrument would, so the track's fader, pan, effects and sends
    all apply to the voice.

    It doesn't synthesise anything itself: Session tells its renderer what to sing
    (Vocals.h), worker threads render phrases ahead of time, and applyToBuffer() only
    copies finished audio (see TrackRenderer for why that is safe on the audio thread).

    Its state holds the voicebank folder ("voice"), its colour ("speaker"), the lyrics' language
    ("language") and the
    auto-pitch strength ("expression"), so changing them is undoable. */
class VocalPlugin final : public te::Plugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()      { return "Voice"; }

    explicit VocalPlugin (te::PluginCreationInfo);
    ~VocalPlugin() override;

    juce::String getName() const override                   { return getPluginName(); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getSelectableDescription() override        { return getName(); }
    BusLayout getBusses() const override                    { return BusLayout::singleStereoInOut(); }
    bool takesMidiInput() override                          { return true; }
    bool isSynth() override                                 { return true; }
    bool producesAudioWhenNoAudioInput() override           { return true; }
    bool canBeAddedToClip() override                        { return false; }
    bool canBeAddedToRack() override                        { return false; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override {}
    void applyToBuffer (const te::PluginRenderContext&) override;

    /** The voicebank folder ("" if none chosen yet, or if its path isn't one on this system). */
    juce::File getVoiceFolder() const;
    void setVoiceFolder (const juce::File&, juce::UndoManager*);

    /** The voicebank's path exactly as the song has it. A song made on another system (a Windows
        path opened on a Mac) keeps it, so saving it here doesn't lose the voice. */
    juce::String getVoicePath() const;
    void setVoicePath (const juce::String&, juce::UndoManager*);

    /** The colour a DiffSinger voice with several sings in: its speaker's name (empty: the first).
        One the voice doesn't have sings as the first. */
    juce::String getSpeaker() const;
    void setSpeaker (const juce::String&, juce::UndoManager*);

    /** The language its lyrics are in: "ja" (Japanese, the default), another its voice names ("zh"), or "en" (English, sung
        with the voicebank's Japanese sounds, see vocal/english/English.h). */
    juce::String getLanguage() const;
    void setLanguage (const juce::String&, juce::UndoManager*);

    /** Auto-pitch strength, 0..2 (see vocal::Expression::strength). */
    float getExpressionStrength() const;
    void setExpressionStrength (float, juce::UndoManager*);

    vocal::TrackRenderer& getRenderer() noexcept            { return renderer; }

    /** Notes played live on this track (a MIDI keyboard, musical typing) sounding now. */
    int liveNotesSounding() const noexcept                  { return liveSounding.load(); }

private:
    vocal::TrackRenderer renderer;
    /** The stand-in sound for live notes (LiveTone.h). Audio thread only. */
    vocal::LiveTone liveTone;
    std::atomic<int> liveSounding { 0 };
    std::atomic<double> sampleRate { 48000.0 };
};

} // namespace label
