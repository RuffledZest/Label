#include "daw/SystemAudio.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <combaseapi.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <propvarutil.h>
 #include <wrl/client.h>
 #pragma comment (lib, "mfuuid.lib")
#endif

namespace label::systemaudio
{

namespace
{
    const juce::StringArray& phoneAndVideo()
    {
        static const juce::StringArray endings { ".m4a", ".aac", ".3gp", ".mp4", ".mov" };
        return endings;
    }
}

#if JUCE_WINDOWS
namespace
{
    using Microsoft::WRL::ComPtr;

    /** Media Foundation, looked up when first needed: Windows "N" editions don't have it, and Label
        must start there too. */
    struct MediaFoundation
    {
        MediaFoundation()
        {
            const auto platform = LoadLibraryW (L"mfplat.dll"), reading = LoadLibraryW (L"mfreadwrite.dll");
            if (platform == nullptr || reading == nullptr)
                return;

            startup = (decltype (startup)) (void*) GetProcAddress (platform, "MFStartup");
            createType = (decltype (createType)) (void*) GetProcAddress (platform, "MFCreateMediaType");
            open = (decltype (open)) (void*) GetProcAddress (reading, "MFCreateSourceReaderFromURL");
            if (startup == nullptr || createType == nullptr || open == nullptr)
                return;

            // Files are read on many threads that don't set COM up; this lets them all use it.
            CO_MTA_USAGE_COOKIE cookie {};
            ready = SUCCEEDED (CoIncrementMTAUsage (&cookie)) && SUCCEEDED (startup (MF_VERSION, MFSTARTUP_LITE));
        }

        HRESULT (WINAPI* startup) (ULONG, DWORD) = nullptr;
        HRESULT (WINAPI* createType) (IMFMediaType**) = nullptr;
        HRESULT (WINAPI* open) (LPCWSTR, IMFAttributes*, IMFSourceReader**) = nullptr;
        bool ready = false;
    };

    const MediaFoundation& mediaFoundation()
    {
        static const MediaFoundation mf;
        return mf;
    }

    constexpr auto audioStream = (DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    constexpr double ticksPerSecond = 1.0e7;

    class Reader final : public juce::AudioFormatReader
    {
    public:
        Reader (juce::FileInputStream* stream, const juce::String& formatName) : AudioFormatReader (stream, formatName)
        {
            const auto& mf = mediaFoundation();
            // Its own copy of the text: JUCE converts a File's in place.
            const auto path = juce::String::fromUTF8 (stream->getFile().getFullPathName().toRawUTF8());

            if (! mf.ready || FAILED (mf.open (path.toWideCharPointer(), nullptr, &reader)))
                return;

            reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
            reader->SetStreamSelection (audioStream, TRUE);

            // Floats, or 16-bit samples from a decoder without them.
            if (! ask (MFAudioFormat_Float, 32) && ! ask (MFAudioFormat_PCM, 16))
                return;

            ComPtr<IMFMediaType> type;
            UINT32 rate = 0, channels = 0;
            PROPVARIANT duration;
            PropVariantInit (&duration);
            if (FAILED (reader->GetCurrentMediaType (audioStream, &type))
                || FAILED (type->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate))
                || FAILED (type->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &channels))
                || FAILED (reader->GetPresentationAttribute ((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &duration)))
                return;

            sampleRate = rate;
            numChannels = channels;
            bitsPerSample = 32;
            usesFloatingPointData = true;
            lengthInSamples = (juce::int64) std::ceil ((double) duration.uhVal.QuadPart * rate / ticksPerSecond);
            PropVariantClear (&duration);
        }

        bool isOpen() const    { return lengthInSamples > 0 && sampleRate > 0 && numChannels > 0; }

        bool readSamples (int* const* dest, int numDest, int destOffset, juce::int64 start, int count) override
        {
            clearSamplesBeyondAvailableLength (dest, numDest, destOffset, start, count, lengthInSamples);
            if (count <= 0)
                return true;

            // Decoding goes forward: going back, or far ahead, starts again from a little earlier
            // (an AAC decoder needs a few blocks before its sound is right).
            const auto blockEnd = blockStart + framesIn (block);
            if (start < blockStart || start > blockEnd + (juce::int64) sampleRate)
                seek (juce::jmax ((juce::int64) 0, start - (juce::int64) (0.1 * sampleRate)));

            while (count > 0)
            {
                const auto end = blockStart + framesIn (block);
                if (start >= end)
                {
                    if (decodeNext())
                        continue;

                    for (int c = 0; c < numDest; ++c) // a little shorter than the file says
                        if (dest[c] != nullptr)
                            juce::zeromem (dest[c] + destOffset, sizeof (int) * (size_t) count);
                    return true;
                }

                if (start < blockStart) // a gap in the file
                {
                    const auto gap = (int) juce::jmin ((juce::int64) count, blockStart - start);
                    for (int c = 0; c < numDest; ++c)
                        if (dest[c] != nullptr)
                            juce::zeromem (dest[c] + destOffset, sizeof (int) * (size_t) gap);
                    advance (start, destOffset, count, gap);
                    continue;
                }

                const auto num = (int) juce::jmin ((juce::int64) count, end - start);
                const auto* from = block.data() + (size_t) (start - blockStart) * numChannels;
                for (int c = 0; c < numDest; ++c)
                    if (dest[c] != nullptr)
                    {
                        auto* to = reinterpret_cast<float*> (dest[c] + destOffset);
                        for (int i = 0; i < num; ++i)
                            to[i] = c < (int) numChannels ? from[(size_t) i * numChannels + (size_t) c] : 0.0f;
                    }
                advance (start, destOffset, count, num);
            }
            return true;
        }

    private:
        static void advance (juce::int64& start, int& offset, int& count, int by)
        {
            start += by;
            offset += by;
            count -= by;
        }

        juce::int64 framesIn (const std::vector<float>& samples) const    { return (juce::int64) (samples.size() / juce::jmax (1u, numChannels)); }

        bool ask (const GUID& format, int bits)
        {
            ComPtr<IMFMediaType> type;
            floats = bits == 32;
            return SUCCEEDED (mediaFoundation().createType (&type))
                && SUCCEEDED (type->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio))
                && SUCCEEDED (type->SetGUID (MF_MT_SUBTYPE, format))
                && SUCCEEDED (type->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, (UINT32) bits))
                && SUCCEEDED (reader->SetCurrentMediaType (audioStream, nullptr, type.Get()));
        }

        void seek (juce::int64 frame)
        {
            PROPVARIANT to;
            PropVariantInit (&to);
            to.vt = VT_I8;
            to.hVal.QuadPart = (LONGLONG) ((double) frame * ticksPerSecond / sampleRate);
            reader->SetCurrentPosition (GUID_NULL, to);
            block.clear();
            blockStart = frame;
            follows = false;
        }

        /** The next block into `block`; false at the end (or where the file is broken). */
        bool decodeNext()
        {
            const auto end = blockStart + framesIn (block);

            for (;;)
            {
                DWORD flags = 0;
                LONGLONG time = 0;
                ComPtr<IMFSample> sample;
                if (FAILED (reader->ReadSample (audioStream, 0, nullptr, &flags, &time, &sample)) || (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) != 0)
                    return false;
                if (sample == nullptr)
                    continue;

                ComPtr<IMFMediaBuffer> buffer;
                BYTE* bytes = nullptr;
                DWORD size = 0;
                if (FAILED (sample->ConvertToContiguousBuffer (&buffer)) || FAILED (buffer->Lock (&bytes, nullptr, &size)))
                    return false;

                if (floats)
                {
                    block.resize (size / sizeof (float));
                    std::memcpy (block.data(), bytes, block.size() * sizeof (float));
                }
                else
                {
                    block.resize (size / sizeof (juce::int16));
                    for (size_t i = 0; i < block.size(); ++i)
                        block[i] = (float) reinterpret_cast<const juce::int16*> (bytes)[i] / 32768.0f;
                }
                buffer->Unlock();

                // Its own time after a seek; then block after block, as times are rounded.
                blockStart = follows ? end : (juce::int64) std::llround ((double) time * sampleRate / ticksPerSecond);
                follows = true;
                return true;
            }
        }

        ComPtr<IMFSourceReader> reader;
        bool floats = true, follows = false;
        std::vector<float> block; // what was decoded last, interleaved
        juce::int64 blockStart = 0;
    };

    struct Format final : juce::AudioFormat
    {
        Format() : AudioFormat ("Windows Media Foundation", phoneAndVideo()) {}

        juce::Array<int> getPossibleSampleRates() override    { return {}; }
        juce::Array<int> getPossibleBitDepths() override      { return {}; }
        bool canDoStereo() override                           { return true; }
        bool canDoMono() override                             { return true; }
        bool isCompressed() override                          { return true; }

        juce::AudioFormatReader* createReaderFor (juce::InputStream* stream, bool deleteStreamIfOpeningFails) override
        {
            if (auto* file = dynamic_cast<juce::FileInputStream*> (stream))
            {
                auto reader = std::make_unique<Reader> (file, getFormatName());
                if (reader->isOpen())
                    return reader.release();
                reader->input = nullptr; // not this reader's to delete
            }
            if (deleteStreamIfOpeningFails)
                delete stream;
            return nullptr;
        }

        std::unique_ptr<juce::AudioFormatWriter> createWriterFor (std::unique_ptr<juce::OutputStream>&, const juce::AudioFormatWriterOptions&) override    { return nullptr; }
    };
}
#endif

void addTo ([[maybe_unused]] juce::AudioFormatManager& formats)
{
   #if JUCE_WINDOWS
    formats.registerFormat (new Format(), false);
   #endif
}

bool isKeptAsWav (const juce::File& file)
{
    const auto ending = file.getFileExtension().toLowerCase();
    // Windows Media and Core Audio files too: JUCE reads each on its own system only.
    return phoneAndVideo().contains (ending) || juce::StringArray { ".wma", ".wmv", ".asf", ".wm", ".caf", ".m4b", ".m4r" }.contains (ending);
}

juce::File wavCopy (const juce::File& file, const juce::File& folder, juce::AudioFormatManager& formats)
{
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0 || ! folder.createDirectory())
        return {};

    const auto copy = folder.getNonexistentChildFile (file.getFileNameWithoutExtension(), ".wav", false);
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (copy);
        const auto options = juce::AudioFormatWriterOptions{}.withSampleRate (reader->sampleRate)
                                 .withNumChannels ((int) reader->numChannels).withBitsPerSample (24);
        if (static_cast<juce::FileOutputStream&> (*stream).openedOk())
            if (const auto writer = juce::WavAudioFormat().createWriterFor (stream, options))
                if (writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples) && writer->flush())
                    return copy;
    }
    copy.deleteFile(); // part of it (a full disk)
    return {};
}

} // namespace label::systemaudio
