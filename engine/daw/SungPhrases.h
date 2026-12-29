#pragma once

#include "vocal/core/SungStore.h"

#include <mutex>

namespace label
{

/** Sung phrases on disk (vocal::SungStore): one file each in a folder of Label's own, shared by all songs.

    Plain terms: the key says everything the sound comes from (the notes, lyrics and curves, the voice and
    vocoder files with their sizes and dates, and Label's version), so a file is right for as long as its key
    is asked for, and nothing has to be told when something changes. A key nobody asks for any more is a
    file that gets old: past `limit` bytes the ones not used for longest go. Everything here can be sung
    again, so a file that can't be written or read is no error. */
class SungPhrases final : public vocal::SungStore
{
public:
    static constexpr juce::int64 usualLimit = 1024LL * 1024 * 1024;     // about 100 minutes of singing
    static constexpr juce::int64 leftFree = 2048LL * 1024 * 1024;       // nothing is kept on a disk with less room

    explicit SungPhrases (const juce::File& folder, juce::int64 limitBytes = usualLimit);

    std::optional<Sung> find (const std::string& key, vocal::RenderQuality) override;
    void keep (const std::string& key, const Sung&) override;

private:
    juce::File fileFor (const std::string& key) const;
    void makeRoom (juce::int64 added);

    const std::string folder; // not a juce::File: several threads use it, and each makes its own
    const juce::int64 limit;
    std::mutex lock;
    juce::int64 total = -1;   // bytes in the folder; -1 until it is first counted
};

} // namespace label
