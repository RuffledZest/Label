#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <optional>
#include <variant>
#include <vector>

/** Warp markers on audio clips (time and pitch, step 5: docs/plan-time.md).

    Plain terms: a warp marker pins a moment of a clip's file (a hit, a beat) to a point in the
    clip. Between two markers the file plays faster or slower so each moment lands on its point,
    at the same pitch: dragging a marker stretches the audio on either side of it. The file's
    start and end are fixed ends, so a clip keeps its length.

    Times are in seconds: `source` in the clip's file, `at` in the clip's own time (where the
    moment plays in the clip at the clip's own tempo, before the song's tempo is followed; as
    recorded, `at` equals `source`).

    Tracktion warps only clips that follow the song's tempo, in real time (patch 0007), so the
    first marker turns Follow Tempo on (the window offers markers only on clips that already
    follow it) at the tempo that keeps the clip's speed: at a steady tempo nothing sounds
    different; with tempo changes inside the clip it now follows them. The last marker removed
    turns warping off again. Every change goes through the edit's undo manager. */
namespace label::warp
{

namespace te = tracktion::engine;

struct Marker
{
    double source = 0.0, at = 0.0;
};

/** The speeds a stretch between two markers can play at (as a clip's own speed: daw/ClipStretch). */
constexpr double minSpeed = 0.25, maxSpeed = 4.0;

/** Two markers closer than this in the file can't be: the stretch between them would be inaudible. */
constexpr double minGap = 0.01;

/** Whether the clip is warped (has markers of its own). */
bool isOn (const te::WaveAudioClip&);

/** The clip's own markers, in order (not the file's fixed start and end). */
std::vector<Marker> markersOf (const te::WaveAudioClip&);

/** Where the moment `source` of the file plays in the clip's own time, warped or not. */
double atOf (const te::WaveAudioClip&, double source);

/** The moment of the file that plays at the clip's own time `at`, warped or not. */
double sourceOf (const te::WaveAudioClip&, double at);

/** Why `add` would refuse, or empty. */
juce::String checkAdd (const te::WaveAudioClip&, double source);

/** Adds a marker at the file's moment `source`, where it plays now (nothing sounds different
    until it is moved). The first one warps the clip. Returns its index, or an error message. */
std::variant<int, juce::String> add (te::WaveAudioClip&, double source);

/** Makes the clip ready for markers (as the first `add` does): it follows the tempo, at the tempo that
    keeps its speed. Returns an error message, or empty. */
juce::String begin (te::WaveAudioClip&);

/** All of the clip's markers at once, in place of those it has (after `begin`): in order of `source`.
    Those `restore` would leave out are left out; returns how many. */
int replace (te::WaveAudioClip&, const std::vector<Marker>&);

/** Moves marker `index` to `at`, kept between its neighbours so no stretch plays slower than
    minSpeed or faster than maxSpeed. Returns where it went. */
double move (te::WaveAudioClip&, int index, double at);

/** Removes marker `index`; with none left the clip isn't warped any more. */
void remove (te::WaveAudioClip&, int index);

/** Removes every marker: the clip plays as it did before it was warped (it still follows the tempo). */
void clear (te::WaveAudioClip&);

/** The markers to save: the clip's own, or the ones kept for it while its file was missing. */
std::vector<Marker> savedOf (const te::WaveAudioClip&);

/** Puts back markers as saved (project.json): warps the clip if there are any. Markers out of
    order, out of the file, or making a stretch play slower than minSpeed or faster than
    maxSpeed are left out; returns how many. With the clip's file missing, nothing is warped and
    the markers are kept as they are for the next save (savedOf). */
int restore (te::WaveAudioClip&, const std::vector<Marker>&);

} // namespace label::warp
