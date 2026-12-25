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

juce::String joinKanaMarks (const juce::String& text)
{
    constexpr juce::juce_wchar voiced = 0x3099, halfVoiced = 0x309a;
    if (! text.containsChar (voiced) && ! text.containsChar (halfVoiced))
        return text;

    std::vector<juce::juce_wchar> joined;
    for (const auto c : text)
    {
        if ((c == voiced || c == halfVoiced) && ! joined.empty())
        {
            auto& last = joined.back();
            const auto katakana = last >= 0x30a0 && last <= 0x30ff;
            const auto kana = katakana ? last - 0x60 : last; // as hiragana
            const auto isHa = kana == 0x306f || kana == 0x3072 || kana == 0x3075 || kana == 0x3078 || kana == 0x307b;
            const auto takesVoice = (kana >= 0x304b && kana <= 0x3062 && kana % 2 == 1)                         // ka to chi
                                 || kana == 0x3064 || kana == 0x3066 || kana == 0x3068;                         // tsu, te, to

            if (c == halfVoiced ? isHa : (isHa || takesVoice))
            {
                last += c == halfVoiced ? 2 : 1;
                continue;
            }
            if (c == voiced && kana == 0x3046) // u to vu
            {
                last = katakana ? 0x30f4 : 0x3094;
                continue;
            }
        }
        joined.push_back (c);
    }
    joined.push_back (0);
    return juce::String (juce::CharPointer_UTF32 (reinterpret_cast<const juce::CharPointer_UTF32::CharType*> (joined.data())));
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
