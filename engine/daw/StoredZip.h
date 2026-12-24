#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <vector>

namespace label
{

/** Writes a ZIP file whose entries are stored as they are (audio hardly gets smaller), copying
    straight from disk to disk. (JUCE's own ZIP writer holds each file in memory first, too much
    for an hour's recording.) Names must be ASCII. Up to 4 GB, the plain ZIP format's limit. */
class StoredZip
{
public:
    explicit StoredZip (juce::FileOutputStream& o) : out (o) {}

    /** Adds everything left in `in`. False if it couldn't (or `stop` said so). */
    bool add (juce::InputStream& in, const juce::String& name, const std::function<bool()>& stop = {});

    /** Writes the list of entries. Nothing can be added after. */
    bool finish();

    static constexpr juce::int64 mostBytes = 0xffffffffLL;

private:
    struct Entry
    {
        juce::String name;
        juce::uint32 crc = 0, size = 0, at = 0;
    };

    void writeFields (const Entry&);

    juce::FileOutputStream& out;
    std::vector<Entry> entries;
};

} // namespace label
