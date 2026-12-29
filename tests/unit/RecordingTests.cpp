// Recording: inputs, arming, takes in the song's audio/ folder, and takes that survive a crash.
#include "TestHelpers.h"
#include "daw/DrumFiles.h"
#include "daw/Project.h"
#include "daw/Recording.h"
#include "daw/SongEnd.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <tracktion_engine/testing/tracktion_EnginePlayer.h>

namespace label::test
{

namespace
{
    /** A 440 Hz test tone, `seconds` long, at 44.1 kHz. */
    juce::AudioBuffer<float> tone (int channels, double seconds)
    {
        juce::AudioBuffer<float> buffer (channels, (int) (seconds * 44100.0));

        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                buffer.setSample (c, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 44100.0));

        return buffer;
    }

    /** Writes `audio` as a 24-bit WAV the way Tracktion records a take (with its start time in the
        broadcast-WAV header), and copies the file as it is on disk while the writer is still open:
        what a crash mid-take leaves behind. Returns the copy; `finished` is the closed file. */
    juce::File writeCutOffTake (const juce::File& folder, const juce::AudioBuffer<float>& audio, juce::int64 startSample,
                                juce::File& finished)
    {
        finished = folder.getChildFile ("Vocal Take 1.wav");
        const auto cutOff = folder.getChildFile ("Vocal Take 1 (crash).wav");
        std::unordered_map<juce::String, juce::String> metadata { { juce::WavAudioFormat::bwavTimeReference, juce::String (startSample) } };

        juce::WavAudioFormat wav;
        auto* stream = new juce::FileOutputStream (finished);
        std::unique_ptr<juce::OutputStream> owned (stream);
        auto writer = wav.createWriterFor (owned, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0)
                                                                                  .withNumChannels (audio.getNumChannels())
                                                                                  .withBitsPerSample (24)
                                                                                  .withMetadataValues (metadata));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        stream->flush(); // the audio is on disk; the header still says "no audio"
        REQUIRE (finished.copyFileTo (cutOff));
        writer.reset();
        return cutOff;
    }

    /** The audio size a WAV's header declares (the "data" chunk's size field). */
    juce::int64 declaredDataBytes (const juce::File& file)
    {
        juce::MemoryBlock bytes;
        file.loadFileAsData (bytes);
        const auto* data = static_cast<const juce::uint8*> (bytes.getData());

        for (size_t i = 12; i + 8 <= juce::jmin ((size_t) 4096, bytes.getSize()); ++i)
            if (std::memcmp (data + i, "data", 4) == 0)
                return (juce::int64) juce::ByteOrder::littleEndianInt (data + i + 4);

        return -1;
    }

    juce::int64 lengthOf (const juce::File& file)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
        return reader != nullptr ? reader->lengthInSamples : -1;
    }

    struct HostedAudio
    {
        HostedAudio (int inputChannels)
            : player (engine(), { .sampleRate = 44100.0, .blockSize = 512, .inputChannels = inputChannels, .outputChannels = 2,
                                  .inputNames = {}, .outputNames = {} })
        {}

        te::test_utilities::EnginePlayer player;
    };
}

TEST_CASE ("a take goes into the song's own folder, whatever the song, the folders above it and the track are called")
{
    TempFolder temp;
    const auto folder = temp.dir.getChildFile ("Music, me@home #1");
    REQUIRE (folder.createDirectory());
    auto song = Project::createUntitled (engine());
    REQUIRE (song->saveAs (folder.getChildFile ("Demo #3, final." LABEL_PROJECT_EXTENSION)).wasOk());
    auto& edit = song->getEdit();
    edit.ensureNumberOfAudioTracks (1);
    auto& track = *te::getAudioTracks (edit)[0];

    const auto nameFor = [&] (const juce::String& trackName)
    {
        track.setName (trackName);
        const auto file = recording::fileForTake (track, ".wav");
        CHECK (file.getParentDirectory() == song->getAudioFolder()); // a slash is no folder either
        return file.getFileName();
    };

    CHECK (nameFor ("Vocal") == "Vocal Take 1.wav");
    CHECK (nameFor ("Lead/Harmony: \"high\"?").endsWith (" Take 1.wav"));
    CHECK (nameFor ("..") == "Recording Take 1.wav");
    CHECK (nameFor (juce::String::fromUTF8 ("\xe6\xad\x8c")) == juce::String::fromUTF8 ("\xe6\xad\x8c Take 1.wav"));
    CHECK (nameFor (juce::String::repeatedString ("long ", 60)).length() < 100);

    REQUIRE (song->getAudioFolder().getChildFile ("Vocal Take 1.wav").replaceWithText ("x"));
    CHECK (nameFor ("Vocal") == "Vocal Take 2.wav");
}

TEST_CASE ("the room for a recording: per input, until 50 MB are left")
{
    constexpr juce::int64 mb = 1024 * 1024;
    CHECK (recording::minutesLeft (50 * mb, 1, 48000.0) == 0.0);
    CHECK (recording::minutesLeft (10 * mb, 1, 48000.0) == 0.0);
    CHECK (recording::minutesLeft (50 * mb + 172800000, 1, 48000.0) == doctest::Approx (10.0)); // 17.28 MB a minute
    CHECK (recording::minutesLeft (50 * mb + 172800000, 2, 48000.0) == doctest::Approx (5.0));
}

TEST_CASE ("a take cut off by a crash is repaired to hold all its audio")
{
    TempFolder temp;
    const auto audio = tone (2, 1.5);
    juce::File finished;
    const auto cutOff = writeCutOffTake (temp.dir, audio, 44100 * 3, finished);

    // As left by the crash, the header says the file holds no audio although 1.5 s is in it.
    // (Never let JUCE read such a file: its reader then parses the audio as header chunks and
    // can crash, which is why recovery repairs takes before anything opens them.)
    CHECK (declaredDataBytes (cutOff) == 0);
    CHECK (cutOff.getSize() > audio.getNumSamples() * 3);

    juce::int64 frames = 0;
    REQUIRE (recording::repairWav (cutOff, frames).wasOk());
    CHECK (frames == audio.getNumSamples());
    CHECK (lengthOf (cutOff) == audio.getNumSamples());

    // The audio reads back as recorded.
    const auto repaired = readAudio (cutOff);
    REQUIRE (repaired.getNumSamples() == audio.getNumSamples());
    for (int i = 0; i < audio.getNumSamples(); i += 997)
        CHECK (repaired.getSample (1, i) == doctest::Approx (audio.getSample (1, i)).epsilon (0.001));

    // A finished file is left exactly as it is, and repairing twice changes nothing.
    juce::MemoryBlock before, after;
    finished.loadFileAsData (before);
    REQUIRE (recording::repairWav (finished, frames).wasOk());
    CHECK (frames == audio.getNumSamples());
    finished.loadFileAsData (after);
    CHECK (before == after);
    REQUIRE (recording::repairWav (cutOff, frames).wasOk());
    CHECK (lengthOf (cutOff) == audio.getNumSamples());

    // Files that aren't WAVs are refused, not damaged.
    const auto text = temp.dir.getChildFile ("notes.wav");
    text.replaceWithText ("not audio");
    CHECK (recording::repairWav (text, frames).failed());
    CHECK (text.loadFileAsString() == "not audio");
}

TEST_CASE ("a WAV with a wrong length in its header is imported as a repaired copy; the file itself stays as it was")
{
    TempFolder temp;
    const auto audio = tone (2, 1.5);
    juce::File finished;
    const auto cutOff = writeCutOffTake (temp.dir, audio, 0, finished);

    // The other way round: a program that streams its output writes the largest size there is.
    juce::MemoryBlock bytes;
    finished.loadFileAsData (bytes);
    auto* data = static_cast<juce::uint8*> (bytes.getData());
    size_t at = 12;
    while (std::memcmp (data + at, "data", 4) != 0)
        at += 8 + juce::ByteOrder::littleEndianInt (data + at + 4);
    std::memset (data + 4, 0xff, 4);
    std::memset (data + at + 4, 0xff, 4);
    const auto streamed = temp.dir.getChildFile ("Streamed.wav");
    REQUIRE (streamed.replaceWithData (bytes.getData(), bytes.getSize()));

    CHECK (recording::hasWrongLength (cutOff));
    CHECK (recording::hasWrongLength (streamed));
    CHECK (lengthOf (streamed) > 44100 * 3600); // what a program that believes the header sees
    CHECK_FALSE (recording::isCutOff (streamed));
    CHECK_FALSE (recording::hasWrongLength (finished));

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto bundle = temp.dir.getChildFile ("Song." LABEL_PROJECT_EXTENSION);
    const auto folder = bundle.getChildFile ("audio");
    REQUIRE (folder.createDirectory());

    for (const auto& file : { cutOff, streamed })
    {
        CAPTURE (file.getFileName());
        juce::MemoryBlock before, after;
        file.loadFileAsData (before);

        const auto items = Project::prepareImport ({ file }, folder, bundle, formats);
        REQUIRE (items.size() == 1);
        CHECK (items[0].error.isEmpty());
        CHECK (items[0].seconds == doctest::Approx (1.5));
        CHECK (items[0].source.isAChildOf (folder));
        CHECK (lengthOf (items[0].source) == audio.getNumSamples());

        // On a pad or in the sampler, the same.
        const auto sound = drumfiles::readable (file, bundle, engine().getAudioFileFormatManager().readFormatManager);
        CHECK (sound.isAChildOf (folder));
        CHECK (lengthOf (sound) == audio.getNumSamples());

        file.loadFileAsData (after);
        CHECK (before == after);
    }

    CHECK (drumfiles::readable (finished, bundle, engine().getAudioFileFormatManager().readFormatManager) == finished);

    // Nothing in it but a header: refused, and no copy is left behind.
    const auto files = folder.getNumberOfChildFiles (juce::File::findFiles);
    const auto empty = temp.dir.getChildFile ("Empty.wav");
    REQUIRE (empty.replaceWithData (bytes.getData(), at + 8));
    CHECK (Project::prepareImport ({ empty }, folder, bundle, formats)[0].error.isNotEmpty());
    CHECK (folder.getNumberOfChildFiles (juce::File::findFiles) == files);
}

TEST_CASE ("the takes journal round-trips and can be cleared")
{
    recording::clearJournal();
    CHECK (recording::readJournal().empty());

    TempFolder temp;
    const std::vector<recording::Take> takes { { 0, temp.dir.getChildFile ("a.wav") }, { 2, temp.dir.getChildFile ("b.wav") } };
    REQUIRE (recording::writeJournal (takes).wasOk());

    const auto read = recording::readJournal();
    REQUIRE (read.size() == 2);
    CHECK (read[1].track == 2);
    CHECK (read[1].file == takes[1].file);

    recording::clearJournal();
    CHECK (recording::readJournal().empty());
    CHECK (! recording::journalFile().exists());
}

TEST_CASE ("a crashed take goes back on its track, where it was recorded")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    edit.ensureNumberOfAudioTracks (2);

    juce::File finished;
    const auto audio = tone (1, 2.0);
    const auto cutOff = writeCutOffTake (song->getAudioFolder(), audio, 44100 * 4, finished);

    juce::String error;
    auto* clip = recording::restoreTake (edit, { 1, cutOff }, error);
    REQUIRE_MESSAGE (clip != nullptr, error);
    CHECK (clip->getTrack() == te::getAudioTracks (edit)[1]);
    CHECK (clip->getPosition().getStart().inSeconds() == doctest::Approx (4.0));
    CHECK (clip->getPosition().getLength().inSeconds() == doctest::Approx (2.0).epsilon (0.001));

    // A take whose track is gone is reported, not guessed at.
    CHECK (recording::restoreTake (edit, { 7, cutOff }, error) == nullptr);
    CHECK (error.isNotEmpty());
}

TEST_CASE ("an armed track records its input into the song's audio folder")
{
    HostedAudio hosted (1);
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    edit.ensureNumberOfAudioTracks (2);
    auto& transport = edit.getTransport();
    transport.ensureContextAllocated();
    edit.dispatchPendingUpdatesSynchronously();

    auto& vocal = *te::getAudioTracks (edit)[1];
    const auto inputs = recording::describeInputs (edit);
    REQUIRE (inputs.size() >= 1);
    const auto inputId = inputs[0]["id"].toString();

    // No input yet: nothing to arm.
    CHECK (recording::inputOf (vocal).isEmpty());
    CHECK (! recording::setArmed (vocal, true));

    REQUIRE (recording::setInput (vocal, inputId));
    CHECK (recording::inputOf (vocal) == inputId);
    CHECK (! recording::setInput (vocal, "no such input"));

    // An input feeds one track: giving it to another track takes it from this one.
    auto& other = *te::getAudioTracks (edit)[0];
    REQUIRE (recording::setInput (other, inputId));
    CHECK (recording::inputOf (vocal).isEmpty());
    REQUIRE (recording::setInput (vocal, inputId));
    CHECK (recording::inputOf (other).isEmpty());

    REQUIRE (recording::setArmed (vocal, true));
    CHECK (recording::isArmed (vocal));
    CHECK (recording::isMonitoring (vocal));
    recording::setMonitoring (vocal, false);
    CHECK (! recording::isMonitoring (vocal));
    edit.dispatchPendingUpdatesSynchronously();

    // The song ends at 0.5 s and loops there, but a take runs past the end instead of looping
    // back or stopping (Session::record turns the loop off; songend leaves it off while recording).
    songend::setManualEnd (edit, 0.5, nullptr);
    songend::setLooping (edit, true);
    songend::sync (edit);
    REQUIRE (transport.looping.get());

    auto audio = tone (1, 1.0);
    transport.looping = false;
    transport.record (false);
    REQUIRE (transport.isRecording());

    for (int block = 0; block < audio.getNumSamples(); block += 4410)
    {
        juce::AudioBuffer<float> part (1, 4410);
        part.copyFrom (0, 0, audio, 0, block, 4410);
        hosted.player.process (part);
        songend::sync (edit);
        songend::enforce (edit);
        CHECK_FALSE (transport.looping.get());
        CHECK (transport.isRecording());
    }

    transport.stop (false, true);

    REQUIRE (vocal.getClips().size() == 1);
    auto* take = dynamic_cast<te::WaveAudioClip*> (vocal.getClips()[0]);
    REQUIRE (take != nullptr);
    const auto file = take->getSourceFileReference().getFile();
    CHECK (file.getParentDirectory() == song->getAudioFolder());
    CHECK (file.getFileName().contains ("Take"));
    CHECK (lengthOf (file) == audio.getNumSamples());
    CHECK (other.getClips().isEmpty());

    recording::setArmed (vocal, false);
    CHECK (! recording::isArmed (vocal));
    REQUIRE (recording::setInput (vocal, {}));
    CHECK (recording::inputOf (vocal).isEmpty());
}

} // namespace label::test
