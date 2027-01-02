// This program asks Windows not to slow it down as background work (engine/app/FullSpeed; main.cpp).
#include "TestHelpers.h"
#include "app/FullSpeed.h"

TEST_CASE ("full speed: Windows doesn't treat the program as background work")
{
   #if JUCE_WINDOWS
    CHECK (label::fullspeed::ask()); // Windows takes the request

    // Not every Windows that takes it also reports it back.
    if (const auto on = label::fullspeed::isOn())
        CHECK (*on);
    else
        MESSAGE ("this Windows doesn't report the setting");
   #else
    CHECK_FALSE (label::fullspeed::ask());
    CHECK_FALSE (label::fullspeed::isOn().has_value());
   #endif
}
