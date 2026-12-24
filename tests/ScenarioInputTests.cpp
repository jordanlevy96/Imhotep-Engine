/** @file ScenarioInputTests.cpp Test-key override behavior. */

#include "controllers/WindowManager.h"

#include <doctest/doctest.h>

TEST_CASE("Scenario key overrides replace physical input")
{
    WindowManager &window = WindowManager::GetInstance();
    struct ResetOverrides
    {
        WindowManager &window;
        ~ResetOverrides() { window.EnableTestInputOverrides(false); }
    } reset{window};

    CHECK_MESSAGE(!window.ShouldIgnorePhysicalInput(),
                  "physical input was suppressed before enabling scenario overrides");
    window.EnableTestInputOverrides(true);
    CHECK_MESSAGE(window.ShouldIgnorePhysicalInput(),
                  "scenario overrides did not suppress physical key, cursor, click, and scroll input");
    CHECK_MESSAGE(!window.IsKeyPressed("RIGHT"), "RIGHT unexpectedly pressed at scenario start");
    window.SetTestKeyPressed("RIGHT", true);
    CHECK_MESSAGE(window.IsKeyPressed("RIGHT"), "scenario RIGHT hold was not exposed");
    CHECK_MESSAGE(!window.IsKeyPressed("LEFT"), "scenario LEFT hold was unexpectedly exposed");
    window.SetTestKeyPressed("RIGHT", false);
    CHECK_MESSAGE(!window.IsKeyPressed("RIGHT"), "scenario RIGHT release was not exposed");
    window.EnableTestInputOverrides(false);
    CHECK_MESSAGE(!window.ShouldIgnorePhysicalInput(),
                  "physical input suppression remained enabled after the scenario override was disabled");
}
