#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** One open song: a Tracktion Edit plus the .label bundle folder it lives in.

    MySong.label/
      project.json   the song (see ProjectFormat.h)
      audio/         imported and recorded audio, copied in so the bundle is self-contained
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

    ~Project();

    te::Edit& getEdit() noexcept                    { return *edit; }
    const juce::File& getBundle() const noexcept    { return bundle; }
    juce::File getAudioFolder() const               { return bundle.getChildFile ("audio"); }
    juce::File getCacheFolder() const               { return bundle.getChildFile ("cache"); }
    bool isUntitled() const noexcept                { return untitled; }
    juce::String getName() const                    { return untitled ? juce::String ("Untitled") : bundle.getFileNameWithoutExtension(); }

    /** The project as project.json content. */
    juce::var toJson();

    /** True if the song differs from what was last saved (or it was never saved). */
    bool hasUnsavedChanges();

    juce::Result save();
    juce::Result saveAs (const juce::File& newBundle);

    /** Copies each file into audio/ and adds it as a clip. With no target track,
        each file gets a new track named after it. Returns the clips created. */
    juce::Array<te::WaveAudioClip*> importAudio (const juce::Array<juce::File>& files,
                                                 te::AudioTrack* targetTrack,
                                                 tracktion::TimePosition start,
                                                 juce::StringArray& errors);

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

    std::unique_ptr<te::Edit> edit;
    std::shared_ptr<juce::File> bundleLocation; // shared with the Edit's file lookup
    juce::File bundle;
    bool untitled;
    juce::String savedJson; // project.json content at the last save/open, for change detection

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Project)
};

} // namespace label
