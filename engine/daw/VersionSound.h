#pragma once

#include "daw/Exporter.h"
#include "daw/Project.h"

/** Hearing an earlier version of the song (File → Earlier Versions…) without opening it.

    Plain terms: a copy of the song is made from that version's project.json, a stretch of it is rendered
    to a file, and the copy goes. The open song isn't touched. Every version is rendered to the same
    loudness, so a louder one doesn't win for being louder. */
namespace label
{

namespace te = tracktion::engine;

class VersionSound final : private juce::Timer
{
public:
    /** How much of the song is rendered, and how loud (LUFS): quiet enough that peaks need no holding back. */
    static constexpr double seconds = 20.0, loudness = -20.0;

    struct Sound
    {
        juce::File file;
        double start = 0; // seconds into the song: earlier than asked for where the version ends before
    };

    explicit VersionSound (te::Engine& e) : engine (e) {}
    ~VersionSound() override    { *alive = false; stop(); }

    /** Renders `song` (project.json's content, of the song in bundle) from `from` seconds into `target`,
        instead of what it was rendering. Message thread; so is done, which isn't called after a stop. */
    void render (const juce::File& bundle, const juce::var& song, double from, double sampleRate, const juce::File& target,
                 std::function<void (juce::Result, Sound)> done);
    void stop();
    bool isBusy() const    { return copy != nullptr; }

    /** Whether a plugin belongs to the copy, not to the user's song. */
    bool owns (const juce::AudioPluginInstance&) const;

private:
    void timerCallback() override;
    /** Has the copy's recordings play their pitch-corrected copies, as in the open song. One the song's
        folder no longer has is made beside the target: the folder stays as it is. */
    void playCorrected();
    void finished (juce::Result);

    te::Engine& engine;
    std::unique_ptr<Project> copy;
    Exporter exporter;
    Exporter::Settings settings;
    Sound sound;
    std::function<void (juce::Result, Sound)> whenDone;
    bool corrected = false;
    int serial = 0; // counts renders and stops: what was asked for before is let go
    juce::ThreadPool correcting { 1 };
    std::shared_ptr<std::atomic<bool>> stopCorrecting = std::make_shared<std::atomic<bool>> (false);
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE (VersionSound)
};

} // namespace label
