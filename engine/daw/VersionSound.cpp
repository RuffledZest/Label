#include "daw/VersionSound.h"

#include "daw/Automation.h"
#include "daw/ClipEdits.h"
#include "daw/PitchEdits.h"
#include "daw/SongEnd.h"
#include "daw/Vocals.h"
#include "isolation/IsolatedPlugin.h"
#include "vocal/core/VocalPlugin.h"

namespace label
{

void VersionSound::render (const juce::File& bundle, const juce::var& song, double from, double sampleRate, const juce::File& target,
                           std::function<void (juce::Result, Sound)> done)
{
    stop();

    juce::String error;
    juce::StringArray warnings;
    copy = Project::open (engine, bundle, error, warnings, &song);
    if (copy == nullptr)
        return done (juce::Result::fail (error), {});

    auto& edit = copy->getEdit();
    double end = songend::manualEnd (edit).value_or (0.0);
    if (end <= 0.0)
        for (auto* track : te::getAudioTracks (edit))
            for (auto* clip : track->getClips())
                end = std::max (end, clip->getPosition().getEnd().inSeconds());

    if (end < 0.1)
    {
        copy.reset();
        return done (juce::Result::fail ("There is nothing to hear in that version."), {});
    }

    // It ends before the place asked for: its last stretch.
    const auto start = from < end - 0.5 ? std::max (0.0, from) : std::max (0.0, end - seconds);
    sound = { target, start };
    settings = {};
    settings.bitDepth = 24;
    settings.sampleRate = juce::jlimit (44100.0, 192000.0, sampleRate);
    settings.range = juce::Range<double> (start, std::min (end, start + seconds));
    settings.loudnessTarget = loudness;
    whenDone = std::move (done);

    for (auto* track : te::getAudioTracks (edit))
        if (vocals::pluginOf (*track) != nullptr)
            vocals::updateRenderer (*track);

    playCorrected();
    startTimer (50);
    timerCallback();
}

void VersionSound::playCorrected()
{
    for (auto* track : te::getAudioTracks (copy->getEdit()))
        for (auto* clip : track->getClips())
        {
            auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);
            if (wave == nullptr || pitchedits::sync (*wave, copy->getBundle()) == juce::File())
                continue;
            const auto needed = pitchedits::sync (*wave, sound.file.getParentDirectory());
            if (needed == juce::File())
                continue;

            // The job's own copies of the paths (CLAUDE.md, "Threads and JUCE").
            correcting.addJob ([original = juce::File (juce::String::fromUTF8 (pitchedits::originalOf (*wave).getFullPathName().toRawUTF8())),
                                target = juce::File (juce::String::fromUTF8 (needed.getFullPathName().toRawUTF8())),
                                edits = pitchedits::editsOf (*wave), stop = stopCorrecting,
                                &formats = engine.getAudioFileFormatManager().readFormatManager]
            {
                if (! stop->load() && ! target.existsAsFile()) // two clips can play the same one
                    pitchedits::renderTo (original, edits, target, formats, [stop] { return stop->load(); });
            });
        }
}

void VersionSound::timerCallback()
{
    if (copy == nullptr)
        return stopTimer();

    // What it plays from first: corrected recordings (one that can't be made plays as recorded, as in the song),
    if (correcting.getNumJobs() > 0)
        return;
    if (! std::exchange (corrected, true))
        for (auto* track : te::getAudioTracks (copy->getEdit()))
            for (auto* clip : track->getClips())
                if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && pitchedits::sync (*wave, copy->getBundle()) != juce::File())
                    pitchedits::sync (*wave, sound.file.getParentDirectory());

    // sung phrases, and copies of files reversed or stretched.
    for (auto* track : te::getAudioTracks (copy->getEdit()))
        if (auto* vocal = vocals::pluginOf (*track))
            if (const auto status = vocal->getRenderer().getStatus(); status.rendered < status.phrases)
                return;
    if (! clipedits::playbackCopiesReady (copy->getEdit()))
        return;

    stopTimer();
    exporter.start (copy->getEdit(), settings, sound.file, [] (float) {}, [this, alive = alive, mine = serial] (juce::Result result, juce::File)
    {
        // Off the exporter's own call: finishing lets go of the song it rendered.
        juce::MessageManager::callAsync ([this, alive, mine, result]
        {
            if (*alive && mine == serial)
                finished (result);
        });
    });
}

void VersionSound::finished (juce::Result result)
{
    exporter.stop();
    copy.reset();
    const auto done = std::exchange (whenDone, nullptr);
    done (result, sound);
}

void VersionSound::stop()
{
    ++serial;
    stopTimer();
    stopCorrecting->store (true);
    correcting.removeAllJobs (true, -1);
    stopCorrecting = std::make_shared<std::atomic<bool>> (false);
    corrected = false;
    exporter.stop();
    copy.reset();
    whenDone = nullptr;
}

bool VersionSound::owns (const juce::AudioPluginInstance& instance) const
{
    if (copy != nullptr)
        for (auto* plugin : te::getAllPlugins (copy->getEdit(), false))
            if (automation::isolatedOf (*plugin) == &instance)
                return true;
    return false;
}

} // namespace label
