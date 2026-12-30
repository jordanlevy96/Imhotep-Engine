/** @file WindowManagerTests.cpp Key names and the behavior of WindowManager with no window open. */

#include "controllers/WindowManager.h"

// Key codes only. Calling GLFW is WindowManager's job.
#include <GLFW/glfw3.h>
#include <doctest/doctest.h>

#include <string>

TEST_CASE("Every key code has a name")
{
    // Numpad Enter and Insert once had none, and pressing either crashed the engine.
    CHECK(WindowManager::KeyName(GLFW_KEY_KP_ENTER) == "KP_ENTER");
    CHECK(WindowManager::KeyName(GLFW_KEY_INSERT) == "INSERT");
    CHECK(WindowManager::KeyName(GLFW_KEY_A) == "A");

    // Codes GLFW does not use, or adds later, get a name too.
    CHECK(WindowManager::KeyName(GLFW_KEY_UNKNOWN) == "UNKNOWN");
    CHECK(WindowManager::KeyName(GLFW_KEY_LAST + 1) == "UNKNOWN");
    for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key)
    {
        CAPTURE(key);
        CHECK(!WindowManager::KeyName(key).empty());
    }
}

TEST_CASE("Without a window, WindowManager answers safely")
{
    WindowManager &window = WindowManager::GetInstance();
    REQUIRE(!window.HasWindow());

    CHECK(window.ShouldClose());
    CHECK(window.GetSize() == glm::vec2(0.0f));
    CHECK(window.GetFramebufferSize() == glm::ivec2(0));
    CHECK(window.GetClipboardText().empty());
    CHECK(!window.IsKeyPressed("A"));
    CHECK(!window.IsMousePressed(MouseButtons::Left));

    // None of these may touch the missing window.
    window.SetClipboardText("text");
    window.SwapBuffers();
    window.CancelClose();
    window.CloseWindow();
    CHECK(window.ShouldClose());
    window.SetFullscreen(true);
    CHECK(!window.IsFullscreen());
}
