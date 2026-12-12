#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Takes.h"
#include "daw/AppFolders.h"
#include "daw/Log.h"
#include "daw/PlainAudio.h"

namespace label
{

namespace
{
    constexpr const char* projectFileName = "project.json";

    // Distinct, mid-lightness hues that read well on the dark timeline.
    const juce::uint32 trackPalette[] { 0xff5b8def, 0xff3ccf7a, 0xffe8b931, 0xffef6b5b,
                                        0xffb07cf0, 0xff3fc6d6, 0xfff08cc0, 0xffa3c95b };

    juce::String toText (const juce::var& json)    { return juce::JSON::toString (json, false); }
}

juce::File Project::untitledFolder()
{
    return localDataFolder().getChildFile ("Untitled");
}

std::unique_ptr<te::Edit> Project::createEmptyEdit (te::Engine& engine, std::shared_ptr<juce::File> bundleLocation)
{
    te::Edit::Options options { engine, te::createEmptyEdit (engine), te::ProjectItemID::createNewID (te::ProjectID{}) };
    options.numAudioTracks = 0;
    options.defaultMasterVolumedB = 0.0f;
    // Tracktion keeps temporary files next to its "edit file"; point that inside cache/,
    // following the bundle if Save As moves it.
    options.editFileRetriever = [bundleLocation] { return bundleLocation->getChildFile ("cache").getChildFile ("engine.edit"); };

    // Label stores clip files as absolute paths, but Tracktion names recorded takes with a path
    // relative to the edit file, and it measures that path from the edit file as if it were a
    // folder ("../../audio/x.wav" from cache/engine.edit) while its own lookup starts from the
    // folder the file is in, one level off: the take would point outside the song. Resolve
    // relative paths the way they are written, and the other way too in case Tracktion fixes it.
    options.filePathResolver = [bundleLocation] (const juce::String& path) -> juce::File
    {
        if (juce::File::isAbsolutePath (path))
            return juce::File (path);

        const auto editFile = bundleLocation->getChildFile ("cache").getChildFile ("engine.edit");
        const auto asWritten = editFile.getChildFile (path);
        const auto fromFolder = editFile.getSiblingFile (path);
        return asWritten.existsAsFile() || ! fromFolder.existsAsFile() ? asWritten : fromFolder;
    };

    return te::Edit::createEdit (std::move (options));
}

Project::Project (std::unique_ptr<te::Edit> e, std::shared_ptr<juce::File> location, bool u)
    : edit (std::move (e)), bundleLocation (std::move (location)), bundle (*bundleLocation), untitled (u)
{
    getAudioFolder().createDirectory();
    getCacheFolder().createDirectory();
}

Project::~Project()
{
    edit->getTransport().stop (false, true);
}

std::unique_ptr<Project> Project::createUntitled (te::Engine& engine)
{
    const auto name = "Untitled " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    const auto bundle = untitledFolder().getNonexistentChildFile (name, "." LABEL_PROJECT_EXTENSION, false);
    bundle.createDirectory();

    auto location = std::make_shared<juce::File> (bundle);
    auto project = std::unique_ptr<Project> (new Project (createEmptyEdit (engine, location), location, true));
    project->edit->getUndoManager().clearUndoHistory();
    return project;
}

std::unique_ptr<Project> Project::open (te::Engine& engine, const juce::File& bundle, juce::String& error,
                                        juce::StringArray& warnings, const juce::var* projectJson)
{
    juce::var json;

    if (projectJson != nullptr)
    {
        json = *projectJson;
    }
    else
    {
        const auto file = bundle.getChildFile (projectFileName);

        if (! file.existsAsFile())
        {
            error = "No " + juce::String (projectFileName) + " in " + bundle.getFullPathName();
            return nullptr;
        }

        if (auto parsed = juce::JSON::parse (file.loadFileAsString(), json); parsed.failed())
        {
            error = projectFileName + juce::String (" is damaged: ") + parsed.getErrorMessage();
            return nullptr;
        }
    }

    auto location = std::make_shared<juce::File> (bundle);
    auto edit = createEmptyEdit (engine, location);

    if (auto result = format::read (json, *edit, bundle, warnings); result.failed())
    {
        error = result.getErrorMessage();
        return nullptr;
    }

    edit->getUndoManager().clearUndoHistory();

    const auto untitled = bundle.isAChildOf (untitledFolder());
    auto project = std::unique_ptr<Project> (new Project (std::move (edit), location, untitled));

    // A recovered project differs from the file on disk until it is saved again.
    if (projectJson == nullptr && ! untitled)
        project->savedJson = toText (project->toJson());

    return project;
}

juce::var Project::toJson()
{
    return format::write (*edit, bundle);
}

bool Project::hasUnsavedChanges()
{
    return savedJson.isEmpty() || toText (toJson()) != savedJson;
}

juce::Result Project::writeProjectFile (const juce::File& bundleDir, const juce::var& json)
{
    // Write to a temporary file and swap it in, so a crash mid-save can't leave a half-written project.
    const auto target = bundleDir.getChildFile (projectFileName);
    juce::TemporaryFile temp (target);

    if (! temp.getFile().replaceWithText (juce::JSON::toString (json, false) + "\n"))
        return juce::Result::fail ("Couldn't write " + target.getFullPathName());

    if (! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Couldn't replace " + target.getFullPathName());

    return juce::Result::ok();
}

juce::Result Project::save()
{
    if (untitled)
        return juce::Result::fail ("This project has no location yet; use Save As.");

    const auto json = toJson();

    if (auto result = writeProjectFile (bundle, json); result.failed())
    {
        logLine ("save failed: " + result.getErrorMessage());
        return result;
    }

    logLine ("saved " + bundle.getFullPathName());

    savedJson = toText (json);
    return juce::Result::ok();
}

juce::Result Project::saveAs (const juce::File& requestedBundle)
{
    const auto newBundle = requestedBundle.withFileExtension (LABEL_PROJECT_EXTENSION);

    if (newBundle == bundle)
        return save();

    if (newBundle.exists())
        return juce::Result::fail (newBundle.getFileName() + " already exists.");

    if (! newBundle.createDirectory())
        return juce::Result::fail ("Couldn't create " + newBundle.getFullPathName());

    // Bring the audio along; the cache can be rebuilt.
    if (! getAudioFolder().copyDirectoryTo (newBundle.getChildFile ("audio")))
        return juce::Result::fail ("Couldn't copy the project's audio to " + newBundle.getFullPathName());

    const auto oldBundle = bundle;
    const auto wasUntitled = untitled;

    // Repoint clips at the copied audio before writing, so the saved paths are relative to the new bundle.
    for (auto* track : te::getAudioTracks (*edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                if (const auto source = wave->getSourceFileReference().getFile(); source.isAChildOf (oldBundle))
                    wave->getSourceFileReference().setToFile (newBundle.getChildFile (source.getRelativePathFrom (oldBundle)),
                                                              te::SourceFileReference::PathStyle::alwaysAbsolute, false);

    takes::relocate (*edit, oldBundle, newBundle);

    bundle = newBundle;
    *bundleLocation = newBundle;
    untitled = false;
    getCacheFolder().createDirectory();

    const auto json = toJson();

    if (auto result = writeProjectFile (bundle, json); result.failed())
    {
        logLine ("save failed: " + result.getErrorMessage());
        return result;
    }

    logLine ("saved " + bundle.getFullPathName());

    savedJson = toText (json);

    if (wasUntitled)
        oldBundle.deleteRecursively();

    return juce::Result::ok();
}

void Project::adoptClipAudio (te::Clip& clip)
{
    auto* wave = dynamic_cast<te::WaveAudioClip*> (&clip);

    if (wave == nullptr)
        return;

    const auto source = wave->getSourceFileReference().getFile();

    if (! source.existsAsFile() || source.isAChildOf (bundle))
        return;

    const auto copy = getAudioFolder().getNonexistentChildFile (source.getFileNameWithoutExtension(), source.getFileExtension(), false);

    if (source.copyFileTo (copy))
        wave->getSourceFileReference().setToFile (copy, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
}

juce::Colour Project::nextTrackColour() const
{
    const auto index = (size_t) te::getAudioTracks (*edit).size() % std::size (trackPalette);
    return juce::Colour (trackPalette[index]);
}

juce::Array<te::WaveAudioClip*> Project::importAudio (const juce::Array<juce::File>& files,
                                                      te::AudioTrack* targetTrack,
                                                      tracktion::TimePosition start,
                                                      juce::StringArray& errors)
{
    return placeImport (prepareImport (files, getAudioFolder(), bundle, edit->engine.getAudioFileFormatManager().readFormatManager),
                        targetTrack, start, errors);
}

std::vector<Project::PreparedImport> Project::prepareImport (const juce::Array<juce::File>& files, const juce::File& audioFolder,
                                                             const juce::File& bundle, juce::AudioFormatManager& formats)
{
    std::vector<PreparedImport> prepared;

    for (const auto& file : files)
    {
        PreparedImport item { file, file, 0.0, {} };
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        {
            item.error = file.getFileName() + " isn't an audio file " LABEL_PRODUCT_NAME " can read.";
            prepared.push_back (item);
            continue;
        }

        item.seconds = (double) reader->lengthInSamples / reader->sampleRate;
        reader.reset();

        // Copy into the bundle so the song never depends on files elsewhere on disk.
        if (! file.isAChildOf (bundle))
        {
            item.source = audioFolder.getNonexistentChildFile (file.getFileNameWithoutExtension(), file.getFileExtension(), false);

            if (! file.copyFileTo (item.source))
            {
                item.source.deleteFile(); // a partial copy (disk full)
                item.error = "Couldn't copy " + file.getFileName() + " into the project.";
            }
        }

        prepared.push_back (item);
    }

    return prepared;
}

juce::Array<te::WaveAudioClip*> Project::placeImport (const std::vector<PreparedImport>& prepared, te::AudioTrack* targetTrack,
                                                      tracktion::TimePosition start, juce::StringArray& errors)
{
    juce::Array<te::WaveAudioClip*> created;

    for (const auto& item : prepared)
    {
        if (item.error.isNotEmpty())
        {
            errors.add (item.error);
            continue;
        }

        const auto& file = item.original;
        const auto& source = item.source;
        const auto length = tracktion::TimeDuration::fromSeconds (item.seconds);
        auto* track = targetTrack;

        if (track == nullptr)
        {
            const auto colour = nextTrackColour();
            auto newTrack = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr);

            if (newTrack == nullptr)
            {
                errors.add ("Couldn't create a track for " + file.getFileName());
                continue;
            }

            newTrack->setName (file.getFileNameWithoutExtension());
            newTrack->setColour (colour);
            track = newTrack.get();
        }

        if (auto clip = track->insertWaveClip (file.getFileNameWithoutExtension(), source, { { start, start + length }, {} }, false))
        {
            playAsRecorded (*clip, { start, start + length });
            // Absolute in memory so moving the bundle (Save As) can't break it; project.json stores it relative.
            clip->getSourceFileReference().setToFile (source, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
            created.add (clip.get());
        }
        else
            errors.add ("Couldn't add " + file.getFileName() + " to the timeline.");
    }

    return created;
}

} // namespace label
