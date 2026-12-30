// This program asks Windows not to slow it down as background work (engine/app/FullSpeed; main.cpp).
#include "TestHelpers.h"
#include "app/FullSpeed.h"

TEST_CASE ("full speed: Windows doesn't treat the program as background work")
{
   #if JUCE_WINDOWS
    CHECK (label::fullspeed::isOn());
   #else
    CHECK_FALSE (label::fullspeed::isOn());
   #endif
}
