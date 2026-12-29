#pragma once

#include "vocal/core/PhraseSinger.h"

#include <optional>
#include <string>

namespace label::vocal
{

/** Where phrases of a voice that sings slowly (DiffSinger) are kept between runs, so a song opens with
    the ones it had instead of singing them all again. The app has one on disk (daw/SungPhrases); the
    plugin and the tests have none unless they set it (VocalEngine::setSungStore). Worker threads. */
struct SungStore
{
    virtual ~SungStore() = default;

    /** A phrase as it was sung; its times count from its first note. */
    struct Sung
    {
        RenderedPhrase phrase;
        juce::StringArray missing;
        RenderQuality quality = RenderQuality::full;
    };

    /** The phrase kept under this key, if it was sung at this quality or a better one. */
    virtual std::optional<Sung> find (const std::string& key, RenderQuality) = 0;
    virtual void keep (const std::string& key, const Sung&) = 0;
};

} // namespace label::vocal
