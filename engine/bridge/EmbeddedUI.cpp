#include "bridge/EmbeddedUI.h"

#if ! defined (LABEL_UI_DEV_SERVER_URL)
 #include <LabelUIData.h>
#endif

namespace label
{

namespace
{
    const char* mimeTypeFor (const juce::String& path)
    {
        static const std::pair<const char*, const char*> types[] {
            { "html", "text/html" },        { "js", "text/javascript" },  { "mjs", "text/javascript" },
            { "css", "text/css" },          { "json", "application/json" }, { "svg", "image/svg+xml" },
            { "png", "image/png" },         { "jpg", "image/jpeg" },      { "webp", "image/webp" },
            { "ico", "image/x-icon" },      { "woff2", "font/woff2" },    { "woff", "font/woff" },
            { "ttf", "font/ttf" },          { "wav", "audio/wav" },       { "wasm", "application/wasm" },
        };

        const auto extension = path.fromLastOccurrenceOf (".", false, false).toLowerCase();

        for (const auto& [ext, type] : types)
            if (extension == ext)
                return type;

        return "application/octet-stream";
    }
}

EmbeddedUI::EmbeddedUI()
{
   #if ! defined (LABEL_UI_DEV_SERVER_URL)
    zip = std::make_unique<juce::ZipFile> (std::make_unique<juce::MemoryInputStream> (LabelUI::ui_zip, (size_t) LabelUI::ui_zipSize, false));
   #endif
}

EmbeddedUI::~EmbeddedUI() = default;

std::optional<juce::WebBrowserComponent::Resource> EmbeddedUI::get (const juce::String& url)
{
    if (zip == nullptr)
        return std::nullopt;

    auto path = url.upToFirstOccurrenceOf ("?", false, false).trimCharactersAtStart ("/");

    if (path.isEmpty())
        path = "index.html";

    const auto* entry = zip->getEntry (path);

    if (entry == nullptr)
        return std::nullopt;

    std::unique_ptr<juce::InputStream> stream (zip->createStreamForEntry (*entry));

    if (stream == nullptr)
        return std::nullopt;

    juce::MemoryBlock block;
    stream->readIntoMemoryBlock (block);

    const auto* bytes = static_cast<const std::byte*> (block.getData());
    return juce::WebBrowserComponent::Resource { { bytes, bytes + block.getSize() }, mimeTypeFor (path) };
}

} // namespace label
