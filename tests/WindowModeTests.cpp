/** @file WindowModeTests.cpp Full screen and the size of the UI, set from Lua in a running game. Needs a display. */

#include "controllers/Game.h"
#include "controllers/ScriptManager.h"
#include "support/LoggedTestMain.h"

#include <chrono>
#include <thread>

namespace
{
    struct Demo
    {
        Game &game = Game::GetInstance();
        WindowManager &window = WindowManager::GetInstance();

        Demo()
        {
            game.SetTestMode(true);
            REQUIRE(game.Initialize("../res/conf/clock_demo.yaml"));
            window.EnableTestInputOverrides(true); // Ignore a real mouse over the window.
        }
        ~Demo() { game.Shutdown(); }

        void Run(const std::string &lua)
        {
            const auto result = ScriptManager::GetInstance().GetLuaState().safe_script(lua, sol::script_pass_on_error);
            REQUIRE_MESSAGE(result.valid(), lua);
        }

        /// The system may take a few frames to change the window.
        template <typename Condition>
        bool Becomes(Condition condition)
        {
            for (int i = 0; i < 100; ++i)
            {
                game.RunFrames(1);
                if (condition())
                {
                    return true;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            return false;
        }

        int ButtonWidth() const
        {
            int x = 0, y = 0, width = 0, height = 0;
            game.htmlRenderer->TryFindInteractiveElementBoundsByHandler("click", "togglePause", x, y, width, height);
            return width;
        }
    };
} // namespace

int main(int argc, char **argv)
{
    return RunLoggedTests(argc, argv, "window-mode-tests.log");
}

TEST_CASE_FIXTURE(Demo, "A script fills the screen and goes back to the window as it was")
{
    const glm::vec2 before = window.GetSize();
    CHECK(!window.IsFullscreen());

    Run("GameManager.window:SetFullscreen(true)");
    CHECK(window.IsFullscreen());
    CHECK_MESSAGE(Becomes([&] { return window.GetSize().x > before.x; }), "the window didn't grow");
    Run("GameManager.window:SetFullscreen(true)"); // Must not take this for the size to go back to.

    Run("GameManager.window:SetFullscreen(false)");
    CHECK(!window.IsFullscreen());
    CHECK_MESSAGE(Becomes([&] { return window.GetSize() == before; }), "the window has another size now");
}

TEST_CASE_FIXTURE(Demo, "A script makes the UI larger")
{
    REQUIRE(Becomes([&] { return ButtonWidth() > 0; }));
    const int before = ButtonWidth();
    Run("GameManager.htmlRenderer:SetPixelRatio(GameManager.htmlRenderer:GetPixelRatio() * 2)");
    // Not exactly: letters of twice the size aren't twice as wide to the pixel.
    CHECK(Becomes([&] { return ButtonWidth() > 1.9 * before && ButtonWidth() < 2.1 * before; }));
    Run("assert(GameManager.window:GetPixelRatio() >= 1)");
}
