/** @file GridDemoTests.cpp The grid demo in a real window, played with test keys and a test mouse. Needs a display. */

#include "controllers/Game.h"
#include "controllers/ScriptManager.h"
#include "support/LoggedTestMain.h"
#include "util/FrameCapture.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cstdlib>

namespace
{
    constexpr float Width = 24.0f; ///< Of the demo's grid, in tiles
    constexpr float Height = 14.0f;

    struct Demo
    {
        Game &game = Game::GetInstance();
        WindowManager &window = WindowManager::GetInstance();

        Demo()
        {
            window.SetHidden(true);
            game.SetTestMode(true);
            REQUIRE(game.Initialize("../res/conf/grid_demo.yaml"));
            window.EnableTestInputOverrides(true); // Ignore a real mouse over the window.
        }
        ~Demo() { game.Shutdown(); }

        void Run(int ticks)
        {
            REQUIRE(game.PlayTicks(ticks, [](int) {}) == ticks);
        }

        void Press(const std::string &key)
        {
            window.SendTestKey(key);
            Run(1);
        }

        void Hold(const std::string &key, int ticks)
        {
            window.SetTestKeyPressed(key, true);
            Run(ticks);
            window.SetTestKeyPressed(key, false);
        }

        /// Where the window shows a place on the grid.
        glm::vec2 OnScreen(float x, float y) const
        {
            const glm::vec3 eye = game.cam->transform.Pos;
            const glm::vec4 clip = game.cam->Projection * glm::lookAt(eye, eye + game.cam->front, game.cam->up) *
                                   glm::vec4(x - Width / 2, 0.0f, y - Height / 2, 1.0f);
            return glm::vec2(clip.x / clip.w + 1.0f, 1.0f - clip.y / clip.w) * window.GetSize() / 2.0f;
        }

        void Point(float x, float y)
        {
            window.SendTestCursor(OnScreen(x, y));
            Run(1);
        }

        void Click(float x, float y, int button = MouseButtons::Left)
        {
            Point(x, y);
            window.SendTestMouseButton(OnScreen(x, y), true, button);
            Run(1);
            window.SendTestMouseButton(OnScreen(x, y), false, button);
            Run(1);
        }

        /// Down and up again before the next tick, as a tap on a trackpad
        void Tap(float x, float y, int button = MouseButtons::Left)
        {
            window.SendTestMouseButton(OnScreen(x, y), true, button);
            window.SendTestMouseButton(OnScreen(x, y), false, button);
            Run(1);
        }

        void Drag(std::initializer_list<glm::vec2> places)
        {
            Point(places.begin()->x, places.begin()->y);
            window.SendTestMouseButton(OnScreen(places.begin()->x, places.begin()->y), true);
            for (const glm::vec2 place : places)
            {
                Point(place.x, place.y);
            }
            const glm::vec2 last = *(places.end() - 1);
            window.SendTestMouseButton(OnScreen(last.x, last.y), false);
            Run(1);
        }

        template <typename T>
        T Lua(const std::string &expression)
        {
            const auto result = ScriptManager::GetInstance().GetLuaState().safe_script("return " + expression,
                                                                                       sol::script_pass_on_error);
            REQUIRE_MESSAGE(result.valid(), expression);
            return result.template get<T>();
        }

        /// "belt east", or "nothing"
        std::string At(int x, int y)
        {
            const std::string tile = "GridDemo.grid:At(" + std::to_string(x) + ", " + std::to_string(y) + ")";
            return Lua<bool>(tile + " ~= nil") ? Lua<std::string>(tile + ".name .. ' ' .. " + tile + ".turn")
                                               : "nothing";
        }
    };
} // namespace

int main(int argc, char **argv)
{
    return RunLoggedTests(argc, argv, "grid-demo-tests.log");
}

TEST_CASE_FIXTURE(Demo, "Walk, build a line by hand, watch it run, save, take it apart and load it again")
{
    // The figure starts at 16.5, 9.5. North of it is the red ground at 17 to 20, 2 to 5.
    const auto walkerY = [this]
    {
        return Lua<double>("select(2, GridDemo.walker:GetPosition())");
    };
    CHECK(walkerY() == doctest::Approx(9.5));
    Hold("W", 36);
    CHECK_MESSAGE(walkerY() == doctest::Approx(6.5), "three tiles in 36 ticks at 5 tiles a second");

    Press("2");
    Click(18.0f, 4.0f);
    CHECK(At(17, 3) == "miner north");
    Press("3");
    Tap(21.5f, 4.5f);
    CHECK(At(21, 4) == "chest north");
    Press("1");
    Drag({{17.5f, 2.5f}, {20.5f, 2.5f}, {20.5f, 4.5f}, {21.5f, 4.5f}});
    CHECK(At(17, 2) == "belt east");
    CHECK(At(20, 2) == "belt south");
    CHECK_MESSAGE(At(20, 4) == "belt east", "the drag ends at the chest, and the last belt points into it");

    if (const char *folder = std::getenv("IMHOTEP_TEST_PICTURES"))
    {
        Run(200);
        Press("2");
        Point(15.0f, 5.0f);
        CHECK(game.CaptureFrame(std::string(folder) + "/grid-demo-built.png", 1));
    }
    Run(600);
    const int arrived = Lua<int>("GridDemo.grid:Contents(21, 4).red or 0");
    CHECK(arrived > 3);

    Press("F5");
    Click(18.0f, 4.0f, MouseButtons::Right);
    Tap(21.5f, 4.5f, MouseButtons::Right);
    CHECK(At(17, 3) == "nothing");
    CHECK(At(21, 4) == "nothing");
    Hold("W", 12);
    Press("F9");
    CHECK(At(17, 3) == "miner north");
    CHECK(Lua<int>("GridDemo.grid:Contents(21, 4).red") >= arrived);
    CHECK_MESSAGE(walkerY() == doctest::Approx(6.5), "the figure is back too");

    Press("4");
    Press("R");
    Click(20.5f, 7.5f);
    CHECK(At(20, 7).rfind("arm ", 0) == 0);

    // Far away nothing can be built, and a miner is in the way.
    Press("3");
    Click(2.5f, 5.5f);
    CHECK(At(2, 5) == "nothing");
    Hold("D", 30);
    Hold("W", 120);
    CHECK_MESSAGE(walkerY() == doctest::Approx(5.3), "stopped at the miner");
    Press("E");
    CHECK(Lua<bool>("next(GridDemo.grid:Contents(8, 10)) == nil"));
    Run(600);
    CHECK_MESSAGE(Lua<int>("GridDemo.grid:Contents(14, 6).green or 0") > 3, "arms fill the mixer and empty it");
}
