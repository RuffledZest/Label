#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <optional>

/** Fades, clip gain, normalize and reverse on audio clips (arranging step 1).

    Plain terms: Tracktion's audio clips already know how to fade, change gain and play
    backwards. Label keeps the user's own fade lengths in properties of its own on the clip
    (labelFadeIn, labelFadeOut), and derives what Tracktion plays from them in sync():

    - With anti-click edge fades on, every edge fades over at least edgeFadeSeconds, so a cut
      never clicks, even where the user drew no fade. The user's values don't change: the
      handles still show 0, and turning the setting off takes the short fades away again.
    - With auto crossfade on, clips that overlap on a track crossfade over the overlap
      (Tracktion works that out from the clips' positions).

    The user's values, curves, gain and reverse are undoable edits on the clip's state; what
    sync() derives is written without undo, because it follows from them. */
namespace label::clipedits
{

namespace te = tracktion::engine;

/** The shortest fade at every edge while anti-click edge fades are on. */
constexpr double edgeFadeSeconds = 0.005;

/** Normalize's default target (peak, dBFS). */
constexpr double defaultNormalizeDb = -1.0;

struct Behaviour
{
    bool autoCrossfade = true;
    bool edgeFades = true;
};

struct Fades
{
    double in = 0, out = 0;              // seconds, the user's own
    te::AudioFadeCurve::Type inCurve = te::AudioFadeCurve::linear;
    te::AudioFadeCurve::Type outCurve = te::AudioFadeCurve::linear;
};

/** "linear", "convex", "concave" or "s"; nothing for any other name. */
std::optional<te::AudioFadeCurve::Type> curveNamed (const juce::String&);
juce::String nameOf (te::AudioFadeCurve::Type);

/** The user's fades (not the derived ones Tracktion plays). */
Fades fadesOf (const te::AudioClipBase&);

/** Sets the user's fade lengths and curves. Lengths are kept inside the clip: if the two
    together are longer than it, both shrink in proportion. */
void setFades (te::AudioClipBase&, Fades, juce::UndoManager*);

/** Mutes or unmutes any clip, through its state so that undo puts it back. */
void setMuted (te::Clip&, bool, juce::UndoManager*);

/** After a split at `time`: the left part keeps its fade-in and loses its fade-out; the right
    part (the new clip) keeps the fade-out and loses the fade-in. */
void afterSplit (te::AudioClipBase& left, te::AudioClipBase& right, juce::UndoManager*);

/** Derives what Tracktion plays from the user's values and the behaviour settings. Cheap when
    nothing changed; call it whenever clips or settings may have changed. */
void sync (te::AudioClipBase&, Behaviour);

/** The loudest sample in the part of the source file the clip plays (dBFS), or nothing when
    the file can't be read or that part is silent. Reads the file. */
std::optional<double> peakDb (te::WaveAudioClip&);

/** The gain that brings the clip's peak to targetDb (clamped to Tracktion's -100..+24 dB). */
double normalizeGain (double peakDb, double targetDb);

/** True once every clip that plays a copy of its file has that copy ready: a reversed clip's
    reversed copy, and a stretched copy for a clip that follows the tempo (daw/ClipTempo).
    Tracktion makes these copies in background render jobs. The file appears on disk before
    Tracktion has re-read it, and until then the clip plays as empty: so this also waits for
    the job to end, not only for the file. */
bool playbackCopiesReady (te::Edit&);

} // namespace label::clipedits
