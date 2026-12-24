#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <memory>
#include <vector>

/** Key-to-sound latency: how long a note played on a MIDI keyboard (or musical typing) takes to
    come out of Label.

    Plain terms: it plays a few short notes on Label's merged MIDI input, the path a keyboard's
    notes take, so whatever track plays MIDI now (the selected or armed one) plays them through its
    instrument, inside Label or in a plugin helper. For each, it times from the moment the note is
    played to the first audio block on the master output that carries it (the "engine" part: the
    wait for the next block, the instrument, the plugin helper's extra block if it has one). The
    audio device then needs its own output latency (buffer and driver) before the sound reaches the
    speakers; that part is what the device reports, not measured. Nothing is recorded or saved.

    The song must be stopped and quiet; the measurement takes about half a second per note. */
namespace label::latency
{

namespace te = tracktion::engine;

struct Result
{
    std::vector<double> engineMs;   // per note, from played to heard on the master output
    double outputMs = 0;            // the device's output latency (buffer included), as reported
    juce::String error;             // set when it couldn't measure

    double median() const;
    double worst() const;
};

/** Measures `notes` notes of one pitch (one the instrument has a sound for) on its own thread; `done` runs on the message thread (unless `alive` is
    false by then). `master` gives the song's master meter now (it goes with the playback
    context, which can be rebuilt meanwhile): asked at the start and again at the end. */
void measure (te::Engine&, std::function<te::LevelMeasurer*()> master, double outputMs, int pitch, int notes,
              std::shared_ptr<bool> alive, std::function<void (Result)> done);

} // namespace label::latency
