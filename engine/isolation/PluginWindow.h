#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace label::isolation
{

/** A plugin's own window, in its helper or in Label itself.

    It stays above Label, not above every program: another program coming to the front covers it
    along with Label, and it hides while Label is minimised. (Windows can tie a window to another
    program's, but then the two share their input: a plugin that hangs would hang Label's window.
    So it looks which program is in front instead. Elsewhere it is always on top, as JUCE has it.)

    Keys the plugin has no use for go to `onKey`: Space plays Label's song from here too. */
class PluginWindow : public juce::DocumentWindow,
                     private juce::Timer
{
public:
    /** `mainWindow`: Label's window (its native handle as a number), 0 if unknown. */
    PluginWindow (const juce::String& name, juce::AudioProcessorEditor* editor, std::int64_t mainWindow)
        : DocumentWindow (name, juce::Colour (0xff141417), DocumentWindow::closeButton), main (mainWindow)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreWithSize (getWidth(), getHeight());
        setAlwaysOnTop (true);
        setVisible (true);

       #if JUCE_WINDOWS
        SetPropW (handle(), marker, (HANDLE) (LONG_PTR) main);
        if (main != 0)
            startTimer (150);
       #endif
    }

    ~PluginWindow() override
    {
       #if JUCE_WINDOWS
        RemovePropW (handle(), marker);
       #endif
    }

    std::function<void (const juce::KeyPress&)> onKey;

    /** Shows it (again) and gives it the keyboard. */
    void bringUp()
    {
        hiddenWithLabel = false;
        setVisible (true);
        toFront (true);
    }

    /** Hides it, and gives the keyboard back to Label. */
    void putAway()
    {
        hiddenWithLabel = false;
        setVisible (false);
       #if JUCE_WINDOWS
        if (main != 0 && IsWindow (mainWindow()) && ! IsIconic (mainWindow()))
            SetForegroundWindow (mainWindow());
       #endif
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        // Held down it comes again and again: once is enough (Space would play and stop by turns).
        if (onKey == nullptr || key == held)
            return onKey != nullptr;

        held = key;
        onKey (key);
        return true;
    }

    bool keyStateChanged (bool) override
    {
        if (held.isValid() && ! held.isCurrentlyDown())
            held = {};
        return false;
    }

private:
   #if JUCE_WINDOWS
    static constexpr const wchar_t* marker = L"LabelPluginWindow";

    HWND handle() const         { return (HWND) getWindowHandle(); }
    HWND mainWindow() const     { return (HWND) (LONG_PTR) main; }

    /** Is the program in front Label, or one of its plugins' windows? */
    bool isLabelInFront (HWND front) const
    {
        DWORD theirs = 0, labels = 0;
        GetWindowThreadProcessId (front, &theirs);
        GetWindowThreadProcessId (mainWindow(), &labels);
        return theirs == GetCurrentProcessId() || theirs == labels
               || GetPropW (GetAncestor (front, GA_ROOTOWNER), marker) == (HANDLE) (LONG_PTR) main;
    }

    void timerCallback() override
    {
        if (! IsWindow (mainWindow()))
            return;

        if (IsIconic (mainWindow()))
        {
            if (isVisible())
            {
                hiddenWithLabel = true;
                setVisible (false);
            }
            return;
        }

        if (hiddenWithLabel)
        {
            hiddenWithLabel = false;
            setVisible (true);
        }

        const auto front = GetForegroundWindow();
        if (! isVisible() || front == nullptr) // none for a moment, while one window hands over to the next
            return;

        const auto above = isLabelInFront (front);
        if (above == isAlwaysOnTop())
            return;

        setAlwaysOnTop (above);

        // Windows puts one that is no longer topmost above the rest: it belongs under the one in front.
        if (! above && (GetWindowLongPtrW (front, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0)
            SetWindowPos (handle(), front, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
   #else
    void timerCallback() override {}
   #endif

    const std::int64_t main;
    bool hiddenWithLabel = false;
    juce::KeyPress held;
};

} // namespace label::isolation
