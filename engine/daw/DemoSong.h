#pragma once

namespace label
{
class Project;
}

/** The demo song: a short finished piece (24 bars, about a minute) to play, look into and take
    apart, for someone who has just installed Label. It's one of the built-in templates ("demo").

    Made in code from Label's own instruments and effects, so there is no file to ship and nothing
    to download. It has no vocal track: Label brings no voice.

    Written for Label. This code is under Label's licence; the song, as music, is CC0 1.0
    (docs/guide/your-music.md), so people can build on it and release what they make. */
namespace label::demosong
{

/** Fills an empty song with it: tempo, key, markers, tracks, their notes, effects and mix. */
void build (Project&);

} // namespace label::demosong
