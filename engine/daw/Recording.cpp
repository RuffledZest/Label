#include "daw/Recording.h"
#include "daw/Recovery.h"
#include "daw/SafeWrite.h"
#include "daw/PlainAudio.h"

#include <optional>

namespace label::recording
{

namespace
{
    bool isAudioInput (const te::InputDeviceInstance& instance)
    {
        auto& device = const_cast<te::InputDeviceInstance&> (instance).getInputDevice();
        return device.getDeviceType() == te::InputDevice::waveDevice;
    }

    juce::Array<te::InputDeviceInstance*> audioInputs (te::Edit& edit)
    {
        juce::Array<te::InputDeviceInstance*> inputs;

        for (auto* instance : edit.getAllInputDevices())
            if (isAudioInput (*instance))
                inputs.add (instance);

        return inputs;
    }

    /** The audio input feeding the track, if any. */
    te::InputDeviceInstance* inputFor (te::AudioTrack& track)
    {
        for (auto* instance : audioInputs (track.edit))
            if (instance->getTargets().contains (track.itemID))
                return instance;

        return nullptr;
    }

    juce::uint32 readU32 (const juce::uint8* p)  { return (juce::uint32) p[0] | ((juce::uint32) p[1] << 8) | ((juce::uint32) p[2] << 16) | ((juce::uint32) p[3] << 24); }
    juce::uint16 readU16 (const juce::uint8* p)  { return (juce::uint16) (p[0] | (p[1] << 8)); }

    bool writeU32At (juce::FileOutputStream& out, juce::int64 position, juce::uint32 value)
    {
        return out.setPosition (position) && out.writeInt ((int) value);
    }
}

juce::File fileForTake (te::Track& track, const juce::String& extension)
{
    // The edit's "file" is cache/engine.edit in the song's folder (Project::createEmptyEdit).
    auto& edit = track.edit;
    const auto editFile = edit.editFileRetriever ? edit.editFileRetriever() : juce::File();
    if (editFile == juce::File())
        return {}; // no song folder: Tracktion chooses

    const auto audio = editFile.getParentDirectory().getSiblingFile ("audio");

    // Only the track's name is made a file name: slashes would be folders, and Windows takes no dot or
    // space at a name's start or end. (Cut short, so the whole path stays one Windows can open.)
    auto name = juce::File::createLegalFileName (track.getName().replaceCharacters ("/\\", "  ")).substring (0, 80).trim();
    name = name.trimCharactersAtStart (". ");
    if (name.isEmpty())
        name = "Recording";

    for (int take = 1;; ++take)
        if (const auto file = audio.getChildFile (name + " Take " + juce::String (take) + extension); ! file.exists())
            return file;
}

//==============================================================================
double minutesLeft (juce::int64 bytesFree, int inputs, double sampleRate)
{
    constexpr double keptFree = 50.0 * 1024 * 1024;
    const auto perMinute = 60.0 * sampleRate * 2 * 3 * juce::jmax (1, inputs);
    return perMinute > 0 ? juce::jmax (0.0, ((double) bytesFree - keptFree) / perMinute) : 0.0;
}

bool hasOpenInput (te::Engine& engine)
{
    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    return device != nullptr && device->getActiveInputChannels().countNumberOfSetBits() > 0;
}

juce::var describeInputs (te::Edit& edit)
{
    juce::Array<juce::var> list;

    if (! hasOpenInput (edit.engine))
        return list;

    // Named after the device ("Microphone Array (Realtek(R) Audio)"); an interface with several
    // inputs adds Tracktion's channel name ("... · Input channel 3 + 4").
    const auto deviceName = edit.engine.getDeviceManager().deviceManager.getAudioDeviceSetup().inputDeviceName;
    const auto inputs = audioInputs (edit);

    for (auto* instance : inputs)
    {
        auto& device = instance->getInputDevice();
        auto* object = new juce::DynamicObject();
        object->setProperty ("id", device.getDeviceID());
        object->setProperty ("name", deviceName.isEmpty() ? device.getName()
                                     : inputs.size() == 1 ? deviceName
                                                          : deviceName + juce::String::fromUTF8 (" \xc2\xb7 ") + device.getName());

        if (auto* wave = dynamic_cast<te::WaveInputDevice*> (&device))
            object->setProperty ("channels", wave->getChannels().getNumChannels());

        list.add (juce::var (object));
    }

    return list;
}

juce::String inputOf (te::AudioTrack& track)
{
    // With no input open, Tracktion's placeholder inputs (which record silence) don't count.
    if (! hasOpenInput (track.edit.engine))
        return {};

    if (auto* instance = inputFor (track))
        return instance->getInputDevice().getDeviceID();

    return {};
}

bool setInput (te::AudioTrack& track, const juce::String& inputId)
{
    auto& edit = track.edit;
    auto* undo = &edit.getUndoManager();
    te::InputDeviceInstance* wanted = nullptr;

    if (inputId.isNotEmpty())
    {
        for (auto* instance : audioInputs (edit))
            if (instance->getInputDevice().getDeviceID() == inputId)
                wanted = instance;

        if (wanted == nullptr)
            return false;
    }

    // The track's current input lets go of it.
    for (auto* instance : audioInputs (edit))
        if (instance != wanted && instance->getTargets().contains (track.itemID))
            (void) instance->removeTarget (track.itemID, undo);

    if (wanted == nullptr)
        return true;

    // One track per input: it leaves whichever track had it.
    for (auto target : wanted->getTargets())
        if (target != track.itemID)
            (void) wanted->removeTarget (target, undo);

    if (! wanted->getTargets().contains (track.itemID))
        if (! wanted->setTarget (track.itemID, true, undo).has_value())
            return false;

    return true;
}

bool isArmed (te::AudioTrack& track)
{
    auto* instance = inputFor (track);
    return instance != nullptr && instance->isRecordingEnabled (track.itemID);
}

bool setArmed (te::AudioTrack& track, bool armed)
{
    auto* instance = inputFor (track);

    if (instance == nullptr)
        return ! armed;

    instance->setRecordingEnabled (track.itemID, armed);
    return true;
}

bool isMonitoring (te::AudioTrack& track)
{
    auto* instance = inputFor (track);
    return instance == nullptr || instance->getInputDevice().getMonitorMode() != te::InputDevice::MonitorMode::off;
}

void setMonitoring (te::AudioTrack& track, bool on)
{
    if (auto* instance = inputFor (track))
        instance->getInputDevice().setMonitorMode (on ? te::InputDevice::MonitorMode::automatic
                                                      : te::InputDevice::MonitorMode::off);
}

//==============================================================================
juce::File journalFile()
{
    return recovery::folder().getChildFile ("Recording.json");
}

juce::Result writeJournal (const std::vector<Take>& takes)
{
    if (takes.empty())
    {
        clearJournal();
        return juce::Result::ok();
    }

    juce::Array<juce::var> list;

    for (const auto& take : takes)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("track", take.track);
        object->setProperty ("file", take.file.getFullPathName());
        list.add (juce::var (object));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("takes", list);

    if (! recovery::folder().createDirectory())
        return juce::Result::fail ("Couldn't create " + recovery::folder().getFullPathName());

    // Written to a temporary file and moved into place, so a crash mid-write can't leave half a journal.
    const auto temp = journalFile().getSiblingFile ("Recording.json.tmp");

    if (! safewrite::all (temp, juce::JSON::toString (juce::var (root))) || ! temp.moveFileTo (journalFile()))
        return juce::Result::fail ("Couldn't write " + journalFile().getFullPathName());

    return juce::Result::ok();
}

std::vector<Take> readJournal()
{
    std::vector<Take> takes;
    const auto json = juce::JSON::parse (journalFile().loadFileAsString());

    if (auto* list = json["takes"].getArray())
        for (const auto& item : *list)
            if (item["track"].isInt() && juce::File::isAbsolutePath (item["file"].toString()))
                takes.push_back ({ (int) item["track"], juce::File (item["file"].toString()) });

    return takes;
}

void clearJournal()
{
    journalFile().deleteFile();
}

//==============================================================================
namespace
{
    /** The length a WAV file's header gives its audio, and how much is really there; {} for other files. */
    std::optional<std::pair<juce::int64, juce::int64>> dataBytes (const juce::File& file)
    {
        const auto fileSize = file.getSize();
        juce::FileInputStream in (file);
        juce::uint8 head[12];

        if (! in.openedOk() || in.read (head, 12) != 12 || std::memcmp (head, "RIFF", 4) != 0 || std::memcmp (head + 8, "WAVE", 4) != 0)
            return {};

        juce::uint8 chunk[8];

        for (juce::int64 position = 12; position + 8 <= fileSize && in.setPosition (position) && in.read (chunk, 8) == 8;)
        {
            const auto size = (juce::int64) readU32 (chunk + 4);

            if (std::memcmp (chunk, "data", 4) == 0)
                return std::pair { size, fileSize - position - 8 };

            position += 8 + size + (size & 1);
        }

        return {};
    }
}

bool isCutOff (const juce::File& file)
{
    const auto bytes = dataBytes (file);
    return bytes.has_value() && bytes->first == 0 && bytes->second > 0;
}

bool hasWrongLength (const juce::File& file)
{
    const auto bytes = dataBytes (file);
    return bytes.has_value() && ((bytes->first == 0 && bytes->second > 0) || bytes->first > bytes->second);
}

juce::File mendedCopy (const juce::File& file, const juce::File& folder)
{
    const auto copy = folder.getNonexistentChildFile (file.getFileNameWithoutExtension(), file.getFileExtension(), false);
    juce::int64 frames = 0;

    if (folder.createDirectory() && file.copyFileTo (copy) && repairWav (copy, frames).wasOk() && frames > 0)
        return copy;

    copy.deleteFile();
    return {};
}

juce::Result repairWav (const juce::File& file, juce::int64& framesOut)
{
    framesOut = 0;
    const auto fileSize = file.getSize();
    juce::FileInputStream in (file);

    if (! in.openedOk())
        return juce::Result::fail ("Couldn't open " + file.getFullPathName());

    juce::uint8 head[12];

    if (in.read (head, 12) != 12 || std::memcmp (head + 8, "WAVE", 4) != 0)
        return juce::Result::fail (file.getFileName() + " isn't a WAV file.");

    if (std::memcmp (head, "RIFF", 4) != 0)
        return juce::Result::fail (file.getFileName() + " is longer than this repair handles (RF64).");

    // Walk the chunks to the format and the audio data.
    int blockAlign = 0;
    juce::int64 position = 12;

    while (position + 8 <= fileSize)
    {
        juce::uint8 chunk[8];

        if (! in.setPosition (position) || in.read (chunk, 8) != 8)
            break;

        const auto size = (juce::int64) readU32 (chunk + 4);

        if (std::memcmp (chunk, "fmt ", 4) == 0)
        {
            juce::uint8 fmt[16];

            if (size < 16 || in.read (fmt, 16) != 16)
                return juce::Result::fail (file.getFileName() + " has a broken format chunk.");

            blockAlign = readU16 (fmt + 12);
        }
        else if (std::memcmp (chunk, "data", 4) == 0)
        {
            if (blockAlign <= 0)
                return juce::Result::fail (file.getFileName() + " has its audio before its format.");

            const auto dataStart = position + 8;
            const auto onDisk = ((fileSize - dataStart) / blockAlign) * blockAlign;
            const auto declaredEnd = dataStart + size;
            const bool claimsTooMuch = size > fileSize - dataStart;
            framesOut = size / blockAlign;

            // The header already covers the audio (a finished file; a pad byte or later chunks may follow).
            if (size >= onDisk && ! claimsTooMuch)
                return juce::Result::ok();

            // Something valid follows the declared data: a finished file with trailing chunks, leave it.
            if (declaredEnd + 8 <= fileSize && size > 0)
            {
                juce::uint8 next[4];

                if (in.setPosition (declaredEnd) && in.read (next, 4) == 4
                    && std::all_of (next, next + 4, [] (juce::uint8 c) { return c >= 32 && c < 127; }))
                    return juce::Result::ok();
            }

            if (dataStart + onDisk > (juce::int64) 0xffffffffu)
                return juce::Result::fail (file.getFileName() + " is longer than this repair handles (over 4 GB).");

            juce::FileOutputStream out (file);

            if (! out.openedOk())
                return juce::Result::fail ("Couldn't write to " + file.getFullPathName());

            out.setPosition (fileSize); // FileOutputStream opens at the end; never truncate a take

            if (! writeU32At (out, position + 4, (juce::uint32) onDisk)
                || ! writeU32At (out, 4, (juce::uint32) (dataStart + onDisk - 8)))
                return juce::Result::fail ("Couldn't write to " + file.getFullPathName());

            out.flush();
            framesOut = onDisk / blockAlign;
            return juce::Result::ok();
        }

        position += 8 + size + (size & 1);
    }

    return juce::Result::fail (file.getFileName() + " has no audio data.");
}

te::WaveAudioClip* restoreTake (te::Edit& edit, const Take& take, juce::String& error)
{
    const auto tracks = te::getAudioTracks (edit);
    auto* track = juce::isPositiveAndBelow (take.track, tracks.size()) ? tracks[take.track] : nullptr;

    if (track == nullptr)
    {
        error = "The track of " + take.file.getFileName() + " is gone.";
        return nullptr;
    }

    juce::int64 frames = 0;

    if (const auto repaired = repairWav (take.file, frames); repaired.failed())
    {
        error = repaired.getErrorMessage();
        return nullptr;
    }

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (take.file.createInputStream().release(), true));

    if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0)
    {
        error = take.file.getFileName() + " holds no audio.";
        return nullptr;
    }

    // Tracktion stores where the take starts in the file (the broadcast-WAV time reference).
    const auto startSample = reader->metadataValues[juce::WavAudioFormat::bwavTimeReference].getLargeIntValue();
    const auto start = tracktion::TimePosition::fromSamples (startSample, reader->sampleRate);
    const auto length = tracktion::TimeDuration::fromSamples (reader->lengthInSamples, reader->sampleRate);

    auto clip = track->insertWaveClip (take.file.getFileNameWithoutExtension(), take.file,
                                       { { start, start + length } }, false);

    if (clip == nullptr)
        error = "Couldn't put " + take.file.getFileName() + " back on its track.";
    else
        playAsRecorded (*clip, { start, start + length });

    return clip.get();
}

} // namespace label::recording
