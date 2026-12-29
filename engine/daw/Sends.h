#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Buses and sends.

    A bus is an audio track of kind "bus" whose first plugin is an Aux Return for
    one of Tracktion's numbered buses (0..maxBuses-1). It holds effects, never clips.
    A send is an Aux Send plugin on a normal track, placed after the track's
    volume/pan (post-fader, so the fader also turns the send down), feeding that bus.

    Sends are kept out of the "user plugins" list (instruments::userPlugins): the UI
    shows them in their own section of the channel strip.
*/
namespace label::sends
{

namespace te = tracktion::engine;

constexpr int maxBuses = 32;

/** The bus number a bus track returns, or -1 if the track isn't a bus. */
int busNumberOf (te::AudioTrack&);

bool isBus (te::AudioTrack&);

/** The bus track for a bus number, if there is one. */
te::AudioTrack* findBus (te::Edit&, int busNumber);

/** The lowest bus number no bus track uses yet, or -1 if all are taken. */
int nextFreeBus (te::Edit&);

/** Turns an empty new track into a bus returning busNumber. */
void makeBus (te::AudioTrack&, int busNumber);

juce::Array<te::AuxSendPlugin*> sendsOf (te::AudioTrack&);

/** The send on this track to this bus, if any. */
te::AuxSendPlugin* findSend (te::AudioTrack&, int busNumber);

/** Adds a post-fader send to busNumber. */
te::AuxSendPlugin* addSend (te::AudioTrack&, int busNumber, float levelDb);

/** Whether a track silenced by a solo still plays into this send: the bus it feeds is what is soloed, and
    the track isn't muted itself. (The bus is then heard alone, with what the tracks send it.) */
bool feedsSoloedBus (te::AuxSendPlugin&);

/** Turns a track's or folder's solo on or off. Which tracks play into a soloed bus is settled when
    playback starts, so a change to a bus's solo starts it again. */
void setSolo (te::Track&, bool on);

/** Removes every send in the edit that feeds busNumber (used when a bus is deleted). */
void removeSendsTo (te::Edit&, int busNumber);

} // namespace label::sends
