// How large the window's contents are drawn (daw/UiSize.h).
#include "TestHelpers.h"
#include "daw/UiSize.h"

using namespace label;

TEST_CASE ("ui size: as chosen where there is room, else as large as fits, never under 100% for that")
{
    CHECK (uisize::shown (100, 960, 600) == 100);
    CHECK (uisize::shown (125, 1920, 1080) == 125);
    CHECK (uisize::shown (200, 1920, 1200) == 200);
    CHECK (uisize::shown (200, 1280, 800) == 133); // both ways round
    CHECK (uisize::shown (150, 1920, 660) == 110);
    CHECK (uisize::shown (150, 960, 600) == 100);
    CHECK (uisize::shown (80, 960, 600) == 80); // smaller always fits
    CHECK (uisize::shown (150, 0, 0) == 100);   // before the window has a size
}

TEST_CASE ("ui size: kept in the settings, a bad value held to the range")
{
    test::TempFolder temp;
    juce::PropertiesFile settings (temp.dir.getChildFile ("Label.settings"), {});

    if (! uisize::forgotten())
    {
        CHECK (uisize::get (settings) == 100);
        uisize::set (settings, 125);
        CHECK (uisize::get (settings) == 125);
        settings.setValue ("uiSize", 9000);
        CHECK (uisize::get (settings) == uisize::largest);
    }
}
