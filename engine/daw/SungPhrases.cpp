#include "daw/SungPhrases.h"
#include "daw/SafeWrite.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace label
{

namespace
{
    constexpr int magic = 0x3147534c; // "LSG1": change it with the layout below
    constexpr const char* pattern = "*.sung";

    /** The part of a key that isn't the song's or the voice's: another version may sing differently. */
    std::string whole (const std::string& key)    { return std::string (LABEL_PRODUCT_VERSION) + "\n" + key; }

    void writeFloats (juce::OutputStream& out, const float* data, int count)
    {
        out.writeInt (count);
        out.write (data, (size_t) count * sizeof (float));
    }

    /** False if the file doesn't hold that many, or one of them isn't a number. */
    bool readFloats (juce::InputStream& in, std::vector<float>& data)
    {
        const auto count = in.readInt();
        const auto bytes = (juce::int64) count * (juce::int64) sizeof (float);

        if (count < 0 || bytes > in.getNumBytesRemaining())
            return false;

        data.resize ((size_t) count);
        return in.read (data.data(), (int) bytes) == (int) bytes
            && std::all_of (data.begin(), data.end(), [] (float v) { return std::isfinite (v); });
    }

    /** A list's length, if the rest of the file could hold it. */
    std::optional<int> readCount (juce::InputStream& in)
    {
        const auto count = in.readInt();
        return count >= 0 && count <= in.getNumBytesRemaining() ? std::optional<int> (count) : std::nullopt;
    }

    std::optional<vocal::SungStore::Sung> read (juce::InputStream& in, const std::string& key)
    {
        vocal::SungStore::Sung sung;
        std::vector<float> audio;

        if (in.readInt() != magic || in.readString().toStdString() != key)
            return {};

        const auto quality = in.readInt();
        if (quality < (int) vocal::RenderQuality::audition || quality > (int) vocal::RenderQuality::full)
            return {};
        sung.quality = (vocal::RenderQuality) quality;

        sung.phrase.start = in.readDouble();
        if (! std::isfinite (sung.phrase.start) || ! readFloats (in, audio) || ! readFloats (in, sung.phrase.basePitch) || ! readFloats (in, sung.phrase.pitch))
            return {};

        sung.phrase.audio.setSize (1, (int) audio.size());
        sung.phrase.audio.copyFrom (0, 0, audio.data(), (int) audio.size());

        const auto phonemes = readCount (in);
        if (! phonemes.has_value())
            return {};
        for (int i = 0; i < *phonemes; ++i)
        {
            vocal::SungPhoneme p;
            p.note = (size_t) juce::jmax (0, in.readInt());
            p.alias = in.readString();
            p.begin = in.readDouble();
            p.overlap = in.readDouble();
            p.word = in.readInt();
            sung.phrase.phonemes.push_back (p);
        }

        const auto missing = readCount (in);
        if (! missing.has_value())
            return {};
        for (int i = 0; i < *missing; ++i)
            sung.missing.add (in.readString());

        return in.readInt() == magic ? std::optional (std::move (sung)) : std::nullopt; // it ends as it began
    }
}

SungPhrases::SungPhrases (const juce::File& f, juce::int64 limitBytes)
    : folder (f.getFullPathName().toStdString()), limit (limitBytes)
{
}

juce::File SungPhrases::fileFor (const std::string& key) const
{
    // Two keys with one name would take each other's place; the key inside says whose the file is.
    return juce::File (juce::String::fromUTF8 (folder.c_str()))
             .getChildFile (juce::String::toHexString (juce::String::fromUTF8 (key.c_str()).hashCode64()) + ".sung");
}

std::optional<vocal::SungStore::Sung> SungPhrases::find (const std::string& key, vocal::RenderQuality quality)
{
    const auto file = fileFor (whole (key));
    juce::MemoryBlock data;

    if (! file.existsAsFile() || ! file.loadFileAsData (data))
        return {};

    juce::MemoryInputStream in (data, false);
    auto sung = read (in, whole (key));

    if (! sung.has_value() || sung->quality < quality)
        return {};

    file.setLastModificationTime (juce::Time::getCurrentTime()); // used now: among the last to go
    return sung;
}

void SungPhrases::keep (const std::string& key, const Sung& sung)
{
    const auto file = fileFor (whole (key));

    if (discarded || sung.phrase.audio.getNumChannels() < 1 || ! file.getParentDirectory().createDirectory())
        return;
    if (const auto room = safewrite::bytesFree (file); room.has_value() && *room < leftFree)
        return;

    juce::MemoryOutputStream out;
    out.writeInt (magic);
    out.writeString (juce::String::fromUTF8 (whole (key).c_str()));
    out.writeInt ((int) sung.quality);
    out.writeDouble (sung.phrase.start);
    writeFloats (out, sung.phrase.audio.getReadPointer (0), sung.phrase.audio.getNumSamples());
    writeFloats (out, sung.phrase.basePitch.data(), (int) sung.phrase.basePitch.size());
    writeFloats (out, sung.phrase.pitch.data(), (int) sung.phrase.pitch.size());

    out.writeInt ((int) sung.phrase.phonemes.size());
    for (const auto& p : sung.phrase.phonemes)
    {
        out.writeInt ((int) p.note);
        out.writeString (p.alias);
        out.writeDouble (p.begin);
        out.writeDouble (p.overlap);
        out.writeInt (p.word);
    }

    out.writeInt (sung.missing.size());
    for (const auto& lyric : sung.missing)
        out.writeString (lyric);
    out.writeInt (magic);

    const auto before = file.getSize();
    if (safewrite::data (file, out.getData(), out.getDataSize()))
        makeRoom ((juce::int64) out.getDataSize() - before);
    if (discarded) // meanwhile
        file.deleteFile();
}

std::vector<juce::File> SungPhrases::files() const
{
    std::vector<juce::File> all;
    for (const auto& entry : juce::RangedDirectoryIterator (juce::File (juce::String::fromUTF8 (folder.c_str())), false, pattern, juce::File::findFiles))
        all.push_back (entry.getFile());
    return all;
}

juce::int64 SungPhrases::size() const
{
    juce::int64 bytes = 0;
    for (const auto& file : files())
        bytes += file.getSize();
    return bytes;
}

void SungPhrases::discard()
{
    discarded = true;
    for (const auto& file : files())
        file.deleteFile();
}

void SungPhrases::makeRoom (juce::int64 added)
{
    const std::scoped_lock sl (lock);

    if (total >= 0 && (total += added) <= limit)
        return;

    struct Kept { juce::File file; juce::int64 size, used; };
    std::vector<Kept> all;
    total = 0;

    for (const auto& entry : juce::RangedDirectoryIterator (juce::File (juce::String::fromUTF8 (folder.c_str())), false, pattern, juce::File::findFiles))
    {
        all.push_back ({ entry.getFile(), entry.getFileSize(), entry.getModificationTime().toMilliseconds() });
        total += all.back().size;
    }

    if (total <= limit)
        return;

    // A fifth more than needed, so this isn't done again for each phrase from here on.
    std::sort (all.begin(), all.end(), [] (const Kept& a, const Kept& b) { return a.used < b.used; });
    for (const auto& k : all)
    {
        if (total <= limit - limit / 5)
            break;
        if (k.file.deleteFile())
            total -= k.size;
    }
}

} // namespace label
