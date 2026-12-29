#pragma once

#include "dsp/Causes.h"

#include <tracktion_engine/tracktion_engine.h>
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <optional>
#include <thread>

namespace label
{

namespace te = tracktion::engine;

/** Renders the song to audio files on a background thread (the UI keeps working),
    reporting progress, and can be cancelled. One export at a time.

    Tracktion does the rendering (te::RenderSpecification, te::RenderQueue): the whole song,
    or a range of it, or one file per track and bus ("stems"), optionally normalised to a
    loudness target. Afterwards each file is measured (te::analyseAudioFile: EBU R128 loudness,
    loudness range and true peak, ITU-R BS.1770-4) for the report the UI shows. */
class Exporter final : private juce::Timer
{
public:
    struct Settings
    {
        juce::String format = "wav";    // "wav", "flac" or "mp3"
        int bitDepth = 24;              // 16, 24, or 32 (WAV only: 32-bit float); not for MP3
        int mp3Kbps = 320;              // MP3 only: constant bit rate, 128 to 320 kb/s
        double sampleRate = 48000.0;
        bool mono = false;              // one channel: left and right together, at half each
        double tailSeconds = 3.0;       // let reverbs and releases ring out past the last clip
        /** The end marker, when the user placed one: the export stops exactly there (no tail).
            Otherwise it runs to the last clip's end plus the tail. */
        std::optional<double> endSeconds;
        /** Only this part of the song (seconds), exactly (no tail), with what still sounds from before
            it: e.g. the ruler range. (Stems and a track start at it afresh.) */
        std::optional<juce::Range<double>> range;
        /** Normalise to this integrated loudness (LUFS). The gain is held back so the true peak
            stays at or below truePeakCeilingDb, so a dynamic song can land quieter. */
        std::optional<double> loudnessTarget;
        double truePeakCeilingDb = -1.0;
        /** One file per track and bus, into the destination folder. A track's stem is its own
            sound (its effects, volume, pan and automation; not its sends); a bus's stem is what
            the tracks send it, through its effects. The master's effects aren't on stems. */
        bool stems = false;
        /** Stems by folder: a folder's tracks make one stem, through its fader and pan, named after
            it; tracks outside folders and buses still get their own. */
        bool stemsByFolder = false;
        /** One track only (bounce in place, daw/Bounce): its clips through its input trim and
            effects, into the destination file; its fader and pan, and its folder's, are left out
            (they stay on the track the bounce makes). They are bypassed while it renders. Not
            with stems; the master's effects are left out. */
        std::optional<te::EditItemID> track;
        /** Stems of these tracks and buses only (empty: all that get one). */
        std::set<te::EditItemID> onlyTracks;
        /** One file for each of these parts of the song, numbered in order, into the destination
            folder: the full mix, exactly from start to end (seconds). The song is rendered once and
            cut, so what rings over a cut goes on in the next file. Not with stems or a track. */
        struct Part
        {
            juce::String name;
            juce::Range<double> range;
        };
        std::vector<Part> parts;
        /** Who made it and what it's called, in the file for players to show. A part's or a stem's
            title gets its own name after the song's. Empty ones aren't written. */
        struct Tags
        {
            juce::String title, artist, album;
        };
        Tags tags;
        /** Measure more than loudness: tone and stereo too (Written::analysis), for the assistant. */
        bool fullAnalysis = false;
        /** Stems only, and instead of measuring each: what each does to them all together (whatCauses). */
        bool causes = false;
    };

    /** The song's sections as parts: from each marker to the next. What comes before the first marker
        is a part of its own if a clip starts there; the last one ends where the whole song would
        (the end marker, or the tail after the last clip). Those shorter than validate allows are
        left out. Empty without markers. */
    static std::vector<Settings::Part> sectionsOf (te::Edit&, const Settings&);

    /** What was written: one entry per file. Loudness values are null when the file is
        silent (or too short to measure). */
    struct Written
    {
        juce::String name;              // the track's name for a stem, else the file's
        juce::File file;
        juce::var integratedLufs, truePeakDb, loudnessRangeLu, maxShortTermLufs;
        juce::StringPairArray tags;     // a FLAC file's, still to be written into it
        te::EditItemID track;           // a track's or bus's own stem: which one
        juce::var analysis;             // all of te::analyseAudioFile's figures (Settings::fullAnalysis)
    };

    ~Exporter() override;

    /** Checks the settings; empty string if fine, otherwise why not. */
    static juce::String validate (const Settings&);

    /** Whether MP3 can be written: the LAME library (libmp3lame, built from cmake/lame) is next
        to the app, or installed where the system finds libraries. */
    static bool canWriteMp3();

    /** The MP3 bit rates offered (kb/s, constant bit rate). */
    static const std::vector<int>& mp3BitRates();

    /** Starts rendering. destination is a file, or a folder for stems (created if needed).
        onDone gets the destination, or an error message; files() then lists what was written. */
    void start (te::Edit&, const Settings&, const juce::File& destination,
                std::function<void (float progress)> onProgress,
                std::function<void (juce::Result, juce::File)> onDone);

    /** After an export with Settings::causes: its sources are files(), in that order. */
    const std::optional<causes::Report>& whatCauses() const noexcept    { return causesFound; }

    void cancel();
    /** Before the song goes: ends a render or measurement at once and waits for it, so nothing uses
        the song any more. The unfinished file is deleted; onDone isn't called. */
    void stop();
    bool isBusy() const noexcept    { return queue != nullptr || analysing; }

    /** The files the last export wrote, with their loudness. */
    const std::vector<Written>& files() const noexcept    { return written; }

    /** While stems render, Tracktion mutes the tracks that feed a bus (so only the bus is heard)
        and restores them afterwards. This gives a track's mute as the user left it. */
    std::optional<bool> userMute (const te::Track&) const;
    /** True while a render changes the song for a while (stems mute bus senders; a bounce
        bypasses faders): that isn't the user's change, and recovery mustn't keep it. */
    bool isRenderingStems() const noexcept  { return queue != nullptr && (! mutesBefore.empty() || ! bypassed.empty()); }

    /** The tracks that get a stem: those with clips (or recordings), and buses something sends
        to; never muted ones. */
    static juce::Array<te::AudioTrack*> stemTracks (te::Edit&);

    /** Label's rule for sends (te::EngineBehaviour::shouldProcessAuxSendWhenTrackIsMuted): a
        muted track is silent everywhere, buses included, except while a stem render mutes it
        so that a bus's stem gets what the track sends without the track itself being heard. */
    static bool sendsWhileMuted (te::AuxSendPlugin&);

private:
    void timerCallback() override;
    void finishRendering();
    void analyse();

    te::Edit* edit = nullptr;
    std::unique_ptr<te::RenderQueue> queue;
    std::vector<juce::String> jobNames;
    std::vector<juce::StringPairArray> jobTags;
    std::vector<te::EditItemID> jobTracks; // stems: whose each is, in jobNames' order
    juce::File destination;
    std::function<void (float)> progressCallback;
    std::function<void (juce::Result, juce::File)> doneCallback;
    std::map<te::EditItemID, bool> mutesBefore;
    /** Faders a bounce bypassed while it renders, put back when it ends. */
    std::vector<te::Plugin::Ptr> bypassed;
    void restoreBypassed();
    std::vector<Written> written;
    std::optional<causes::Report> causesFound;

    /** Files Label writes itself from a rendered mix: sections cut from the whole song, and mono
        files (Tracktion's own mono keeps the left side only). */
    struct Cut
    {
        juce::String name;
        juce::Range<double> range;
        juce::File file;
        juce::StringPairArray tags;
        std::shared_ptr<juce::TemporaryFile> mix; // stereo, 32-bit float; range is in it
    };
    std::vector<Cut> cuts;
    Settings settings;
    te::RenderSpecification finalSpec; // the format to cut them in

    std::thread analysis;
    std::atomic<bool> analysing { false }, abortAnalysis { false };
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace label
