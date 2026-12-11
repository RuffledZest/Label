#include "vocal/utau/TextEncoding.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <iconv.h>
#endif

namespace label::vocal
{

namespace
{
    juce::String decodeShiftJis (const char* bytes, size_t size)
    {
        if (size == 0)
            return {};

       #if JUCE_WINDOWS
        const auto wide = MultiByteToWideChar (932, 0, bytes, (int) size, nullptr, 0);

        if (wide <= 0)
            return juce::String (juce::CharPointer_UTF8 (bytes), size); // best effort

        juce::HeapBlock<wchar_t> buffer ((size_t) wide + 1, true);
        MultiByteToWideChar (932, 0, bytes, (int) size, buffer.get(), wide);
        return juce::String (buffer.get(), (size_t) wide);
       #else
        // CP932 is Microsoft's Shift-JIS (what UTAU banks really use); not every iconv knows it.
        auto converter = iconv_open ("UTF-8", "CP932");

        if (converter == (iconv_t) -1)
            converter = iconv_open ("UTF-8", "SHIFT_JIS");

        if (converter == (iconv_t) -1)
            return juce::String::createStringFromData (bytes, (int) size);

        std::vector<char> out (size * 3 + 4);
        auto* in = const_cast<char*> (bytes);
        auto inLeft = size;
        auto* outPtr = out.data();
        auto outLeft = out.size();

        while (inLeft > 0)
        {
            if (iconv (converter, &in, &inLeft, &outPtr, &outLeft) == (size_t) -1)
            {
                if (errno == EILSEQ || errno == EINVAL)
                {
                    // Skip a byte that isn't Shift-JIS rather than giving up on the file.
                    ++in;
                    --inLeft;
                    continue;
                }

                break;
            }
        }

        iconv_close (converter);
        return juce::String::fromUTF8 (out.data(), (int) (outPtr - out.data()));
       #endif
    }
}

juce::String decodeVoicebankText (const void* data, size_t size)
{
    auto* bytes = static_cast<const char*> (data);

    if (size >= 3 && (juce::uint8) bytes[0] == 0xEF && (juce::uint8) bytes[1] == 0xBB && (juce::uint8) bytes[2] == 0xBF)
        return juce::String::fromUTF8 (bytes + 3, (int) size - 3);

    // UTF-16 with a byte-order mark (Notepad's "Unicode"): some voicebanks' readmes and terms.
    if (size >= 2 && (((juce::uint8) bytes[0] == 0xFF && (juce::uint8) bytes[1] == 0xFE)
                      || ((juce::uint8) bytes[0] == 0xFE && (juce::uint8) bytes[1] == 0xFF)))
        return juce::String::createStringFromData (data, (int) size);

    if (juce::CharPointer_UTF8::isValidString (bytes, (int) size))
        return juce::String::fromUTF8 (bytes, (int) size);

    return decodeShiftJis (bytes, size);
}

juce::String readVoicebankText (const juce::File& file)
{
    juce::MemoryBlock data;

    if (! file.loadFileAsData (data))
        return {};

    return decodeVoicebankText (data.getData(), data.getSize());
}

} // namespace label::vocal
