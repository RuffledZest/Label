#include "daw/Project.h"
#include "daw/Folders.h"
#include "daw/Freeze.h"
#include "daw/KeptSound.h"
#include "daw/PitchEdits.h"
#include "daw/SafeWrite.h"
#include "daw/TrackOrder.h"
#include "daw/ProjectFormat.h"
#include "daw/SongVersions.h"
#include "daw/Takes.h"
#include "daw/AppFolders.h"
#include "daw/Log.h"
#include "daw/PlainAudio.h"
#include "daw/Recording.h"
#include "daw/SystemAudio.h"
#include "daw/ClipTempo.h"
#include "daw/Instruments.h"

namespace label
{

namespace
{
    constexpr const char* projectFileName = "project.json";

    // Distinct, mid-lightness hues that read well on the dark timeline.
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

    auto edit = te::Edit::createEdit (std::move (options));
    edit->editPanLaw = te::PanLaw3dBSides; // a song from before format 19 may ask for another (format::read)
    return edit;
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

    // Freeze files no track plays (left by unfreezing): no undo history can freeze them again
    // now. Not when recovering, as the song on disk may still play one.
    if (projectJson == nullptr)
    {
        freeze::removeUnused (*edit, freeze::folderIn (bundle));
        pitchedits::removeUnused (*edit, bundle); // corrected copies of edits undone or changed before saving
    }

    const auto untitled = bundle.isAChildOf (untitledFolder());
    auto project = std::unique_ptr<Project> (new Project (std::move (edit), location, untitled));

    const auto opened = toText (project->forgetHistory());

    // A recovered project differs from the file on disk until it is saved again.
    if (projectJson == nullptr && ! untitled)
        project->savedJson = opened;
        ++project->savedCount;

    return project;
}

namespace
{
    /** A track's clips by time, ahead of its plugins: the order Tracktion puts them in by itself soon
        after a change (ClipList::sortClips), which would be a new undo step. */
    void sortClips (te::AudioTrack& track)
    {
        struct Sorter
        {
            static int place (const juce::ValueTree& v)
            {
                return v.hasType (te::IDs::AUTOMATIONTRACK) ? 0 : te::Clip::isClipState (v) ? 1 : v.hasType (te::IDs::PLUGIN) ? 2
                     : v.hasType (te::IDs::OUTPUTDEVICES) ? 3 : v.hasType (te::IDs::LFOS) ? 4 : -1;
            }

            int compareElements (const juce::ValueTree& a, const juce::ValueTree& b) const
            {
                if (const auto by = place (a) - place (b); by != 0 || place (a) != 1)
                    return by;
                const double x = a[te::IDs::start], y = b[te::IDs::start];
                return x < y ? -1 : y < x ? 1 : 0;
            }
        } sorter;
        track.state.sort (sorter, nullptr, true);
    }
}

juce::var Project::forgetHistory()
{
    te::TrackList::sortTracksByType (edit->state, nullptr);
    for (auto* track : te::getAudioTracks (*edit))
        sortClips (*track);
    auto json = toJson(); // plugins write their parameters into their state the first time
    auto& um = edit->getUndoManager();
    um.beginNewTransaction(); // no step name left pending for a later write to take
    um.clearUndoHistory();
    return json;
}

juce::var Project::toJson()
{
    return format::write (*edit, bundle);
}

bool Project::hasUnsavedChanges()
{
    return savedJson.isEmpty() || toText (toJson()) != savedJson;
}

std::unique_ptr<Project> Project::createFromTemplate (te::Engine& engine, const juce::File& templateBundle, juce::String& error,
                                                      juce::StringArray& warnings)
{
    if (! templateBundle.getChildFile (projectFileName).existsAsFile())
    {
        error = "That template is missing or damaged.";
        return nullptr;
    }

    const auto name = "Untitled " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    const auto bundle = untitledFolder().getNonexistentChildFile (name, "." LABEL_PROJECT_EXTENSION, false);

    if (! templateBundle.copyDirectoryTo (bundle))
    {
        bundle.deleteRecursively();
        error = "Couldn't copy the template.";
        return nullptr;
    }

    auto project = open (engine, bundle, error, warnings);
    if (project == nullptr)
        bundle.deleteRecursively();
    return project;
}

juce::Result Project::saveAsTemplate (const juce::File& requested)
{
    const auto target = requested.withFileExtension (LABEL_PROJECT_EXTENSION);

    if (target.exists())
        return juce::Result::fail (target.getFileNameWithoutExtension() + " already exists.");

    if (! target.createDirectory())
        return juce::Result::fail ("Couldn't create " + target.getFullPathName());

    // Paths in project.json are relative to this song's bundle ("audio/..."); the template gets
    // the same audio folder, so they hold there too.
    const auto json = toJson();
    if (getAudioFolder().isDirectory() && ! getAudioFolder().copyDirectoryTo (target.getChildFile ("audio")))
    {
        target.deleteRecursively();
        return juce::Result::fail ("Couldn't copy the song's audio into the template.");
    }

    // Frozen tracks stay frozen in songs made from it.
    if (const auto frozen = freeze::folderIn (bundle); frozen.isDirectory() && ! frozen.copyDirectoryTo (freeze::folderIn (target)))
    {
        target.deleteRecursively();
        return juce::Result::fail ("Couldn't copy the song's freeze files into the template.");
    }

    // Pitch-corrected copies, so songs made from it play them at once (they can be made again).
    if (const auto pitch = pitchedits::folderIn (bundle); pitch.isDirectory())
        pitch.copyDirectoryTo (pitchedits::folderIn (target));

    if (auto result = writeProjectFile (target, json); result.failed())
    {
        target.deleteRecursively();
        return result;
    }

    return juce::Result::ok();
}

juce::Result Project::writeProjectFile (const juce::File& bundleDir, const juce::var& json)
{
    // Write to a temporary file and swap it in, so a crash mid-save can't leave a half-written project.
    const auto target = bundleDir.getChildFile (projectFileName);
    juce::TemporaryFile temp (target);

    if (! safewrite::all (temp.getFile(), juce::JSON::toString (json, false) + "\n"))
        return juce::Result::fail ("Couldn't write " + target.getFullPathName() + ".\n" + safewrite::likelyReason (target));

    // What this save replaces can be opened again (File → Earlier Versions…).
    songversions::keepCurrent (bundleDir, temp.getFile());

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
    ++savedCount;
    return juce::Result::ok();
}

juce::File Project::nextVersionOf (const juce::File& bundle)
{
    auto name = bundle.getFileNameWithoutExtension();
    int number = 1;

    // A version's number is short and stands alone: "Take 5" goes on to 6; "Summer 2026" and "B52" are names.
    const auto last = name.fromLastOccurrenceOf (" ", false, false);
    if (last.length() < name.length() && last.isNotEmpty() && last.length() <= 3 && last.containsOnly ("0123456789"))
    {
        number = last.getIntValue();
        name = name.upToLastOccurrenceOf (" ", false, false);
    }

    juce::File next;
    do
        next = bundle.getSiblingFile (name + " " + juce::String (++number) + "." LABEL_PROJECT_EXTENSION);
    while (next.exists());

    return next;
}

void Project::pointAtBundle (const juce::File& oldBundle, const juce::File& newBundle)
{
    for (auto* track : te::getAudioTracks (*edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                if (const auto source = wave->getSourceFileReference().getFile(); source.isAChildOf (oldBundle))
                    wave->state.setProperty (te::IDs::source, newBundle.getChildFile (source.getRelativePathFrom (oldBundle)).getFullPathName(),
                                             nullptr); // where a file is isn't an edit to undo

    takes::relocate (*edit, oldBundle, newBundle);
    freeze::relocate (*edit, oldBundle, newBundle);
    pitchedits::relocate (*edit, oldBundle, newBundle);
}

void Project::followSaveAs()
{
    for (const auto& former : formerBundles)
        pointAtBundle (former, bundle);

    freeze::adopt (*edit, bundle);
}

juce::Result Project::saveAs (const juce::File& requestedBundle, bool keepOldFolder)
{
    const auto newBundle = requestedBundle.withFileExtension (LABEL_PROJECT_EXTENSION);

    if (newBundle == bundle)
        return save();

    if (newBundle.exists())
        return juce::Result::fail (newBundle.getFileName() + " already exists.");

    if (! newBundle.createDirectory())
        return juce::Result::fail ("Couldn't create " + newBundle.getFullPathName() + ".\n" + safewrite::likelyReason (newBundle));

    // A copy that fails (a full disk, a file in use) takes the half-made song with it, so that Save As
    // under the same name can be tried again.
    const auto giveUp = [&newBundle] (const juce::String& why)
    {
        newBundle.deleteRecursively();
        return juce::Result::fail (why);
    };

    // Bring the audio along; the cache can be rebuilt.
    if (! getAudioFolder().copyDirectoryTo (newBundle.getChildFile ("audio")))
    {
        juce::int64 size = 0;
        for (const auto& file : getAudioFolder().findChildFiles (juce::File::findFiles, true))
            size += file.getSize();

        newBundle.deleteRecursively(); // first: what was copied is room again
        return giveUp ("Couldn't copy the project's audio to " + newBundle.getFullPathName() + ".\n" + safewrite::likelyReason (newBundle, size));
    }

    // And the frozen tracks' files, so they stay frozen.
    if (const auto frozen = freeze::folderIn (bundle); frozen.isDirectory() && ! frozen.copyDirectoryTo (freeze::folderIn (newBundle)))
        return giveUp ("Couldn't copy the project's freeze files to " + newBundle.getFullPathName());

    // And the sounds kept for when a plugin is missing. The song is whole without them.
    if (const auto kept = keptsound::folderIn (bundle); kept.isDirectory() && ! kept.copyDirectoryTo (keptsound::folderIn (newBundle)))
        keptsound::folderIn (newBundle).deleteRecursively();

    // And the pitch-corrected copies the clips play (they could be made again, but not at once).
    if (const auto pitch = pitchedits::folderIn (bundle); pitch.isDirectory() && ! pitch.copyDirectoryTo (pitchedits::folderIn (newBundle)))
        return giveUp ("Couldn't copy the project's pitch-corrected audio to " + newBundle.getFullPathName());

    const auto oldBundle = bundle;
    const auto wasUntitled = untitled;

    // Repoint clips at the copied audio before writing, so the saved paths are relative to the new bundle.
    pointAtBundle (oldBundle, newBundle);
    formerBundles.push_back (oldBundle);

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
    ++savedCount;

    if (wasUntitled && ! keepOldFolder)
        oldBundle.deleteRecursively();

    return juce::Result::ok();
}

void Project::adoptClipAudio (te::Clip& clip)
{
    auto* wave = dynamic_cast<te::WaveAudioClip*> (&clip);

    if (wave == nullptr)
        return;

    // With pitch edits it plays a corrected copy from the other song: its recording comes along,
    // and the copy is made again here.
    if (! pitchedits::editsOf (*wave).empty())
    {
        const auto original = pitchedits::originalOf (*wave);
        auto here = original;
        if (original.existsAsFile() && ! original.isAChildOf (bundle))
        {
            here = getAudioFolder().getNonexistentChildFile (original.getFileNameWithoutExtension(), original.getFileExtension(), false);
            if (! original.copyFileTo (here))
                here = original;
        }
        pitchedits::restore (*wave, here, pitchedits::editsOf (*wave));
        return;
    }

    const auto source = wave->getSourceFileReference().getFile();

    if (! source.existsAsFile() || source.isAChildOf (bundle))
        return;

    const auto copy = getAudioFolder().getNonexistentChildFile (source.getFileNameWithoutExtension(), source.getFileExtension(), false);

    if (source.copyFileTo (copy))
        wave->getSourceFileReference().setToFile (copy, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
}

juce::Colour Project::nextTrackColour() const
{
    const auto& colours = trackorder::palette();
    const auto hex = colours[folders::tracksInOrder (*edit).size() % colours.size()]; // folders count too
    return juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) hex.substring (1).getHexValue32()));
}

/** Whether the track is still as + Track made it: audio, empty, and named "Audio 3" by the app. */
static bool isUnnamedAndEmpty (te::AudioTrack& track)
{
    const auto name = track.getName();
    return instruments::kindOf (track) == "audio" && track.getClips().isEmpty() && takes::foldersOf (track).empty()
        && name.startsWith ("Audio ") && name.length() > 6 && name.substring (6).containsOnly ("0123456789");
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

        // Cut off by a crash, or written with a wrong length: the song gets a repaired copy (nothing may
        // read such a file before that: see recording::isCutOff).
        const bool mended = recording::hasWrongLength (file);
        if (mended)
            item.source = recording::mendedCopy (file, audioFolder);

        // A phone's recording, or a video's sound: the song gets a WAV of it (daw/SystemAudio).
        const bool converted = ! mended && systemaudio::isKeptAsWav (file);
        if (converted)
            item.source = systemaudio::wavCopy (file, audioFolder, formats);

        std::unique_ptr<juce::AudioFormatReader> reader (item.source == juce::File() ? nullptr : formats.createReaderFor (item.source));

        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        {
            item.error = converted ? file.getFileName() + " couldn't be opened. Convert it to WAV or MP3 and try again."
                                   : file.getFileName() + " isn't an audio file " LABEL_PRODUCT_NAME " can read.";
            reader.reset();
            if (mended || converted)
                item.source.deleteFile();
            prepared.push_back (item);
            continue;
        }

        item.seconds = (double) reader->lengthInSamples / reader->sampleRate;
        reader.reset();

        // Copy into the bundle so the song never depends on files elsewhere on disk.
        if (! mended && ! converted && ! file.isAChildOf (bundle))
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
    const bool nameTrack = targetTrack != nullptr && isUnnamedAndEmpty (*targetTrack);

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
            // A loop from a library (its file says its tempo) follows the song's tempo.
            cliptempo::followIfLoop (*clip);
            if (nameTrack && created.isEmpty())
                track->setName (file.getFileNameWithoutExtension());
            created.add (clip.get());
        }
        else
            errors.add ("Couldn't add " + file.getFileName() + " to the timeline.");
    }

    return created;
}

} // namespace label
