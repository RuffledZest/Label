#include "app/NativeWindow.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <dwmapi.h>
 #pragma comment (lib, "dwmapi.lib")
#endif

namespace label::native
{

#if JUCE_WINDOWS
namespace
{
    // Windows wants colours as 0x00BBGGRR.
    COLORREF toColorRef (juce::Colour c)
    {
        return RGB (c.getRed(), c.getGreen(), c.getBlue());
    }

    // Values from the Windows 11 SDK; spelled out so older SDK headers still compile.
    constexpr DWORD useImmersiveDarkMode = 20;
    constexpr DWORD captionColour = 35;
    constexpr DWORD textColour = 36;
}

void setWebViewStartupBackground (juce::Colour c)
{
    // Documented WebView2 switch, read when the WebView starts: ARGB hex.
    const auto argb = juce::String::toHexString ((int) c.getARGB()).paddedLeft ('0', 8).toUpperCase();
    SetEnvironmentVariableW (L"WEBVIEW2_DEFAULT_BACKGROUND_COLOR", argb.toWideCharPointer());
}

void setTitleBarColours (juce::Component& window, juce::Colour background, juce::Colour text)
{
    auto* peer = window.getPeer();
    if (peer == nullptr)
        return;

    auto hwnd = (HWND) peer->getNativeHandle();

    // Dark mode first (Windows 10 1809+), then exact colours where supported (Windows 11).
    const BOOL dark = TRUE;
    DwmSetWindowAttribute (hwnd, useImmersiveDarkMode, &dark, sizeof (dark));

    const auto caption = toColorRef (background);
    DwmSetWindowAttribute (hwnd, captionColour, &caption, sizeof (caption));

    const auto captionText = toColorRef (text);
    DwmSetWindowAttribute (hwnd, textColour, &captionText, sizeof (captionText));
}

bool isInFront (juce::Component& window)
{
    auto* peer = window.getPeer();
    return peer != nullptr && GetForegroundWindow() == (HWND) peer->getNativeHandle();
}
#else
bool isInFront (juce::Component&) { return true; }
void setWebViewStartupBackground (juce::Colour) {}
void setTitleBarColours (juce::Component&, juce::Colour, juce::Colour) {}
#endif

} // namespace label::native
