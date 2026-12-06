#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/** Running ONNX models in the voice helper (M6), through ONNX Runtime (ORT). Helper-only code: Label
    itself never loads ORT.

    Telemetry: Label's own ORT build (step 1) will have none compiled in. Until the source is back on
    GitHub, the helper uses Microsoft's official build (owner, 6 Dec 2026), whose telemetry is ON by
    default, so the helper switches it off every way ORT offers:
      1. ORT_DISABLE_TELEMETRY=1 in the helper's environment before ORT loads: Label sets it when it
         starts the helper, and the helper sets it again first thing. On Linux and macOS this stops
         ORT's uploader (1DS) completely, per Microsoft's Privacy.md.
      2. ORT is loaded late: the C++ API is initialised by hand (ORT_API_MANUAL_INIT) and on Windows
         the library is delay-loaded, so nothing of ORT runs before step 1.
      3. DisableTelemetryEvents right after the environment is created. On Windows this is the one
         that matters: Microsoft's Windows library reports through Windows' own event tracing (ETW)
         rather than 1DS and doesn't read the variable. Microsoft notes a minimal initialisation event
         may come before the call; whether Windows uploads it follows the user's Windows diagnostic
         data setting. */
namespace label::voicehost::onnx
{

/** Sets ORT_DISABLE_TELEMETRY=1 for this process (and its children). Call before ORT loads. */
void disableTelemetryBeforeLoading();

/** A tensor going in or out of a model: its name, element type, shape and raw little-endian data. */
struct Tensor
{
    enum class Type { float32, int64, boolean };

    std::string name;
    Type type = Type::float32;
    std::vector<int64_t> shape;
    juce::MemoryBlock data;

    size_t elements() const;
};

class Runtime final
{
public:
    /** Loads ORT, creates its environment and turns its telemetry events off. Throws
        std::runtime_error if ORT can't be loaded. `threads`: how many threads one model run may
        use (ORT's own pool; kept small so it doesn't starve Label's audio). */
    explicit Runtime (int threads = 2);
    ~Runtime();

    /** Runs a model (loaded on first use and kept) and returns all its outputs. Inputs are checked
        against the model's own input names first. Throws std::runtime_error with a message for the
        user. */
    std::vector<Tensor> run (const juce::File& model, const std::vector<Tensor>& inputs);

    /** The names of a model's inputs (loads it if needed). Voices differ in which inputs their
        models take, so the chain gives each model only what it asks for. */
    std::vector<std::string> inputNames (const juce::File& model);

    /** Frees a model's session (its memory). */
    void forget (const juce::File& model);

    bool telemetryEventsDisabled() const noexcept   { return eventsOff; }
    std::string version() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    bool eventsOff = false;
};

} // namespace label::voicehost::onnx
