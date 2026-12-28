#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** One open song: a Tracktion Edit plus the .label bundle folder it lives in.

    MySong.label/
      project.json   the song (see ProjectFormat.h)
      audio/         imported and recorded audio, copied in so the bundle is self-contained
      freeze/        frozen tracks' audio (daw/Freeze)
      cache/         derived data (waveform peaks, renders); safe to delete

    A new song starts "untitled" in Label's local app-data folder, so imports and
    autosave work before the first Save As moves it somewhere the user chooses.
*/
class Project final
{
public:
    static std::unique_ptr<Project> createUntitled (te::Engine&);

    /** Opens a bundle. If projectJson is given it is used instead of the bundle's
        project.json (crash recovery). Non-fatal problems go into warnings. */
    static std::unique_ptr<Project> open (te::Engine&, const juce::File& bundle, juce::String& error,
                                          juce::StringArray& warnings, const juce::var* projectJson = nullptr);

    /** A new untitled song made from a template (a bundle saved by saveAsTemplate): the template
        is copied, audio included, so the song's saves never touch it. */
    static std::unique_ptr<Project> createFromTemplate (te::Engine&, const juce::File& templateBundle, juce::String& error,
                                                        juce::StringArray& warnings);

    ~Project();

    te::Edit& getEdit() noexcept                    { return *edit; }
    const juce::File& getBundle() const noexcept    { return bundle; }
    juce::File getAudioFolder() const               { return bundle.getChildFile ("audio"); }
    juce::File getCacheFolder() const               { return bundle.getChildFile ("cache"); }
    bool isUntitled() const noexcept                { return untitled; }
    juce::String getName() const                    { return untitled ? juce::String ("Untitled") : bundle.getFileNameWithoutExtension(); }

    /** The project as project.json content. */
    juce::var toJson();

    /** Starts the undo history afresh (a song just opened or made from a template). What Tracktion
        and the plugins still do to a new song by themselves happens first, without undo: the track
        list's tidy-up sort (Tracktion sorts after tracks are added, later, through the undo
        manager) and the plugins' first write of their parameters. Otherwise those became the song's
        first undo step, a nameless one, with Ctrl+Z live straight after opening. Returns the song
        as project.json content. */
    juce::var forgetHistory();

    /** True if the song differs from what was last saved (or it was never saved). */
    /** Goes up each time the saved copy that hasUnsavedChanges compares with changes (a save or
        Save As): an answer worked out before it is out of date. */
    int getSavedCount() const noexcept { return savedCount; }

    bool hasUnsavedChanges();

    juce::Result save();
    /** An untitled song's old folder goes, unless keepOldFolder (something else still plays from it). */
    juce::Result saveAs (const juce::File& newBundle, bool keepOldFolder = false);

    /** After an undo, a redo or a paste: what they bring back can name its audio in the folder the song
        had before a Save As (an untitled song's is gone by then). Points it at the song's folder now. */
    void followSaveAs();

    /** Where a new version of a saved song goes: beside it, numbered after it ("Song" -> "Song 2",
        "Song 2" -> "Song 3"), past the numbers that are taken. */
    static juce::File nextVersionOf (const juce::File& bundle);

    /** Writes the song as it is now, audio included, to a new bundle that isn't this song's (a
        template); the song stays where it is, unsaved changes and all. Fails if it exists. */
    juce::Result saveAsTemplate (const juce::File& templateBundle);

    /** Copies each file into audio/ and adds it as a clip. With no target track,
        each file gets a new track named after it. Returns the clips created.
        (prepareImport then placeImport, both on this thread.) */
    juce::Array<te::WaveAudioClip*> importAudio (const juce::Array<juce::File>& files,
                                                 te::AudioTrack* targetTrack,
                                                 tracktion::TimePosition start,
                                                 juce::StringArray& errors);

    /** A file ready to place: checked as audio and copied into the song (or why not). */
    struct PreparedImport
    {
        juce::File original, source;
        double seconds = 0;
        juce::String error;
    };

    /** The slow half of an import, safe on a worker thread (large files take a while to copy):
        reads each file's length and copies it into audioFolder unless it is already inside
        bundle. Give it private copies of the files (see Session::importFiles). */
    static std::vector<PreparedImport> prepareImport (const juce::Array<juce::File>& files, const juce::File& audioFolder,
                                                      const juce::File& bundle, juce::AudioFormatManager&);

    /** The quick half, on the message thread: tracks and clips for the prepared files. */
    juce::Array<te::WaveAudioClip*> placeImport (const std::vector<PreparedImport>&, te::AudioTrack* targetTrack,
                                                 tracktion::TimePosition start, juce::StringArray& errors);

    /** If a clip's audio lives outside this bundle (e.g. pasted from another song),
        copies it into audio/ and repoints the clip. */
    void adoptClipAudio (te::Clip&);

    /** Colour for the next new track, cycling through a fixed palette. */
    juce::Colour nextTrackColour() const;

    static juce::File untitledFolder();

private:
    Project (std::unique_ptr<te::Edit>, std::shared_ptr<juce::File> bundleLocation, bool untitled);
    static std::unique_ptr<te::Edit> createEmptyEdit (te::Engine&, std::shared_ptr<juce::File> bundleLocation);
    juce::Result writeProjectFile (const juce::File& bundleDir, const juce::var& json);
    void pointAtBundle (const juce::File& oldBundle, const juce::File& newBundle);

    std::unique_ptr<te::Edit> edit;
    std::shared_ptr<juce::File> bundleLocation; // shared with the Edit's file lookup
    juce::File bundle;
    std::vector<juce::File> formerBundles; // where it was before each Save As
    bool untitled;
    juce::String savedJson; // project.json content at the last save/open, for change detection
    int savedCount = 0;     // goes up each time savedJson does (getSavedCount)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Project)
};

} // namespace label
