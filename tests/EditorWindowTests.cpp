/** @file EditorWindowTests.cpp The editor in a real window, driven through its input handlers. Needs a display. */
#include "controllers/Registry.h"
#include "components/WorldTransform.h"
#include "controllers/WindowManager.h"
#include "editor/Editor.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"
#include "systems/HTMLRendererMT.h"
#include "systems/ReactiveUI.h"
#include "systems/RenderSystem.h"
#include "systems/SpriteSystem.h"

#include <stb_image.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
    /// A running editor with EditorTest.yaml open, at 1 framebuffer pixel per window unit.
    struct EditorWindow
    {
        Editor &editor = Editor::GetInstance();
        WindowManager &window = WindowManager::GetInstance();
        HTMLRendererMT &page = HTMLRendererMT::GetInstance();
        bool open = true; ///< False once the editor has closed itself

        EditorWindow()
        {
            window.SetSimulatedPixelRatio(1.0f);
            REQUIRE(editor.Initialize());
            window.EnableTestInputOverrides(true); // Ignore a real mouse over the window.
            Settle();
        }

        ~EditorWindow()
        {
            editor.Shutdown();
            window.SetSimulatedPixelRatio(0.0f);
        }

        std::shared_ptr<LuaUIState> State() const { return ReactiveUI::GetInstance().GetLuaState(); }

        template <typename T> T Get(const std::string &path) const { return State()->GetValue(path).as<T>(); }

        /// Runs frames until the page on screen shows the current state.
        void Settle()
        {
            for (int pass = 0; pass < 2 && open; ++pass)
            {
                open = editor.RunFrame();
                if (open)
                {
                    const auto revision = page.LoadHTMLAndGetRevision(ReactiveUI::GetInstance().GetRenderedHTML());
                    REQUIRE(page.WaitForHTMLRevision(revision, std::chrono::seconds(5)));
                }
            }
        }

        struct Box
        {
            int x = 0, y = 0, width = 0, height = 0; ///< Framebuffer pixels
        };

        bool Has(const std::string &handler, const std::string &event = "click") const
        {
            Box box;
            return page.TryFindInteractiveElementBoundsByHandler(event, handler, box.x, box.y, box.width, box.height);
        }

        Box Find(const std::string &handler, const std::string &event = "click") const
        {
            Box box;
            REQUIRE_MESSAGE(page.TryFindInteractiveElementBoundsByHandler(event, handler, box.x, box.y, box.width,
                                                                          box.height),
                            "nothing on the page runs ", handler);
            return box;
        }

        /// Center of an element, in the window units the mouse uses.
        glm::vec2 Center(const Box &box) const
        {
            return glm::vec2(box.x + box.width / 2.0f, box.y + box.height / 2.0f) / window.GetPixelRatio();
        }

        void Click(const std::string &handler)
        {
            const glm::vec2 at = Center(Find(handler));
            window.SendTestCursor(at);
            window.SendTestMouseButton(at, true);
            window.SendTestMouseButton(at, false);
            Settle();
        }

        /// Handler of the first row in the object list.
        std::string SelectFirstObject() const
        {
            const int id = Get<sol::table>("data.entities")[1]["id"];
            return "selectEntity(" + std::to_string(id) + ")";
        }

        void Key(const std::string &key, int mods = 0)
        {
            window.SendTestKey(key, mods);
            Settle();
        }

        /// Copies a scene to a file of the test's own and opens that.
        void OpenCopy(const std::filesystem::path &path, const std::string &scene)
        {
            std::filesystem::copy_file(scene, path);
            State()->SetValue("data.scene.path", path.string());
            Click("openScene");
            REQUIRE(Get<std::string>("data.scene.currentPath") == path.string());
        }

        /// Opens a copy of VaporQube's scene and selects one of its objects.
        void OpenVaporQube(const std::filesystem::path &path, const std::string &object)
        {
            OpenCopy(path, "../res/games/vaporqube/scenes/Scene.yaml");
            Select(object);
        }

        /// The object list, in order, with a space after each name.
        std::string Names() const
        {
            std::string names;
            const auto entities = Get<sol::table>("data.entities");
            for (size_t i = 1; i <= entities.size(); ++i)
            {
                names += entities[i]["name"].get<std::string>() + " ";
            }
            return names;
        }

        void Select(const std::string &object)
        {
            for (const auto &[index, entity] : Get<sol::table>("data.entities"))
            {
                if (entity.as<sol::table>()["name"].get<std::string>() == object)
                {
                    const int id = entity.as<sol::table>()["id"];
                    Click("selectEntity(" + std::to_string(id) + ")");
                    return;
                }
            }
            FAIL("no object named ", object);
        }

        /// Drags a setting's slider from one place on it to another (0 left, 1 right), in small steps.
        void Drag(const std::string &key, float from, float to)
        {
            const Box track = Find("grabControl(\"" + key + "\")", "mousedown");
            const auto at = [&](float across)
            {
                return glm::vec2(track.x + across * track.width, track.y + track.height / 2.0f) / window.GetPixelRatio();
            };
            window.SendTestCursor(at(from));
            window.SendTestMouseButton(at(from), true);
            Settle();
            for (int step = 1; step <= 2; ++step)
            {
                window.SendTestCursor(at(from + (to - from) * step / 2.0f));
                Settle();
            }
            window.SendTestMouseButton(at(to), false);
            Settle();
        }

        /// Holds a mouse button from one place in the window to another.
        void DragMouse(const glm::vec2 &from, const glm::vec2 &to, int button, int mods = 0)
        {
            window.SendTestCursor(from);
            window.SendTestMouseButton(from, true, button, mods);
            for (int step = 1; step <= 4; ++step)
            {
                window.SendTestCursor(from + (to - from) * (step / 4.0f));
                REQUIRE(editor.RunFrame());
            }
            window.SendTestMouseButton(to, false, button);
            Settle();
        }

        /// What the inspector shows for a setting of the selected object.
        std::string Setting(const std::string &key) const
        {
            for (const auto &[index, control] : Get<sol::table>("data.controls.all"))
            {
                if (control.as<sol::table>()["key"].get<std::string>() == key)
                {
                    return control.as<sol::table>()["value"];
                }
            }
            return "";
        }

        /// The scene view as PNG, after the ground has had time to load its tiles.
        std::string Picture()
        {
            for (int frame = 0; frame < 20; ++frame)
            {
                REQUIRE(editor.RunFrame());
            }
            std::string png, error;
            REQUIRE_MESSAGE(editor.CaptureFramePNG(true, png, error), error);
            return png;
        }

        void Type(const std::string &text)
        {
            window.SendTestText(text);
            Settle();
        }

        /// Presses and drags the mouse in the shader panel. Lines count from the first one that shows, columns from 0.
        void DragCode(int fromLine, int fromColumn, int toLine, int toColumn)
        {
            const Box code = Find("pressCode($event)", "mousedown");
            const float column = Find("measureCode").width / 50.0f;
            const float row = std::ceil(std::round(Get<float>("data.fontSize") * 0.75f) * 1.45f);
            const auto at = [&](int line, int place)
            {
                return glm::vec2(code.x + (place + 6) * column, code.y) / window.GetPixelRatio() + glm::vec2(1.0f, (line + 0.5f) * row);
            };
            DragMouse(at(fromLine, fromColumn), at(toLine, toColumn), 0);
        }

        void ScrollCode(float up)
        {
            window.SendTestCursor(Center(Find("pressCode($event)", "mousedown")));
            window.SendTestScroll({0.0f, up});
            Settle();
        }

        /// Puts the cursor in the code, at the end of the first line that has this text. Returns its row on screen.
        int ClickCode(const std::string &text)
        {
            ScrollCode(100.0f);
            std::string html;
            size_t found = std::string::npos;
            for (int rows = 0; rows < 60 && found == std::string::npos; ++rows)
            {
                html = Get<std::string>("data.code.html");
                found = html.find(text);
                ScrollCode(found == std::string::npos ? -0.5f : 0.0f);
            }
            REQUIRE_MESSAGE(found != std::string::npos, text, " does not show in ", html);
            int line = -1;
            for (size_t row = html.find("code-row"); row < found; row = html.find("code-row", row + 1))
            {
                ++line;
            }
            DragCode(line, 0, line, 0);
            Key("END");
            return line;
        }

        /// Runs frames until something is so, for at most a few seconds.
        template <typename Check> bool Await(const Check &check)
        {
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!check() && std::chrono::steady_clock::now() < end)
            {
                Settle();
            }
            return check();
        }

        /// Leaves an unsaved change in a scene file of the test's own.
        void EditCopyOfScene(const std::filesystem::path &path)
        {
            OpenCopy(path, "../res/scenes/EditorTest.yaml");
            Click("setSceneSidebarTab('modules')");
            Click("toggleSceneStrict");
            REQUIRE(Get<bool>("data.scene.dirty"));
        }
    };
}

int main(int argc, char **argv)
{
    return RunLoggedTests(argc, argv, "logs/editor-window-tests.log");
}

TEST_CASE_FIXTURE(EditorWindow, "Controls keep their size on a Retina display")
{
    const Box standard = Find("toggleMenu(\"file\")");
    const int panel = Find("beginResizeLeft($event)", "mousedown").x;

    window.SetSimulatedPixelRatio(2.0f);
    Settle();
    const Box retina = Find("toggleMenu(\"file\")");
    // Twice the pixels for the same size. They once had as many pixels as before, so they looked half as big.
    CHECK(retina.height == doctest::Approx(standard.height * 2).epsilon(0.05));
    CHECK(retina.width == doctest::Approx(standard.width * 2).epsilon(0.05));
    CHECK(Find("beginResizeLeft($event)", "mousedown").x == doctest::Approx(panel * 2).epsilon(0.02));
}

TEST_CASE_FIXTURE(EditorWindow, "Waiting for the page also waits for its new size")
{
    const Box standard = Find("toggleMenu(\"file\")");
    const std::string html = ReactiveUI::GetInstance().GetRenderedHTML();
    const auto before = page.LoadHTMLAndGetRevision(html);
    page.SetPixelRatio(2.0f);
    const auto after = page.LoadHTMLAndGetRevision(html); // The same page, so only its size is new.
    CHECK(after > before);
    REQUIRE(page.WaitForHTMLRevision(after, std::chrono::seconds(5)));
    CHECK(Find("toggleMenu(\"file\")").height == doctest::Approx(standard.height * 2).epsilon(0.05));
}

TEST_CASE_FIXTURE(EditorWindow, "Clicks and drags land where the mouse is, at 1x and 2x")
{
    for (const float ratio : {1.0f, 2.0f})
    {
        CAPTURE(ratio);
        window.SetSimulatedPixelRatio(ratio);
        Settle();
        Click("setSceneSidebarTab('game')");
        CHECK(Get<std::string>("data.scene.sidebarTab") == "game");
        Click("setSceneSidebarTab('scene')");
        CHECK(Get<std::string>("data.scene.sidebarTab") == "scene");

        // Dragging the splitter by 30 makes the panel 30 narrower.
        const int before = Get<int>("data.layout.leftWidth");
        const glm::vec2 from = Center(Find("beginResizeLeft($event)", "mousedown"));
        const glm::vec2 to = from - glm::vec2(30.0f, 0.0f);
        window.SendTestCursor(from);
        window.SendTestMouseButton(from, true);
        Settle();
        window.SendTestCursor(to);
        Settle();
        window.SendTestMouseButton(to, false);
        Settle();
        CHECK(Get<int>("data.layout.leftWidth") == before - 30);
        CHECK_FALSE(Get<bool>("data.resizing.active"));
    }
}

TEST_CASE_FIXTURE(EditorWindow, "Every menu opens and every item in it can be clicked, at 1x and 2x")
{
    sol::table methods = Get<sol::table>("methods");
    for (const float ratio : {1.0f, 2.0f})
    {
        window.SetSimulatedPixelRatio(ratio);
        Settle();
        const glm::ivec2 screen = window.GetFramebufferSize();
        for (const auto &[index, menu] : Get<sol::table>("data.menus"))
        {
            const std::string id = menu.as<sol::table>()["id"];
            CAPTURE(ratio);
            CAPTURE(id);
            Click("toggleMenu(\"" + id + "\")");
            CHECK(Get<std::string>("data.openMenu") == id);
            for (const auto &[position, value] : menu.as<sol::table>()["items"].get<sol::table>())
            {
                sol::table item = value.as<sol::table>();
                const std::string itemId = item["id"];
                CAPTURE(itemId);
                const Box box = Find("runMenuItem(\"" + itemId + "\")");
                CHECK(box.x + box.width <= screen.x);
                CHECK(box.y + box.height <= screen.y);
                const sol::optional<std::string> action = item["action"];
                CHECK((action || item["view"].valid()));
                if (action)
                {
                    CHECK_MESSAGE(methods[*action].get_type() == sol::type::function, "no method named ", *action);
                }
            }
            Click("closeMenu");
            CHECK(Get<std::string>("data.openMenu").empty());
        }
    }
}

TEST_CASE_FIXTURE(EditorWindow, "Menu items do what they say, also where they cover the scene")
{
    const int font = Get<int>("data.fontSize");
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"fontUp\")");
    CHECK(Get<int>("data.fontSize") == font + 1);
    CHECK(Get<std::string>("data.openMenu").empty());

    Click("toggleMenu(\"tools\")");
    Click("runMenuItem(\"gameConfig\")");
    CHECK(Get<std::string>("data.scene.sidebarTab") == "game");

    // An item whose time has not come stays off, and says so by keeping the menu open.
    Click("toggleMenu(\"edit\")");
    Click("runMenuItem(\"undo\")");
    CHECK(Get<std::string>("data.openMenu") == "edit");
    Key("ESCAPE");
    CHECK(Get<std::string>("data.openMenu").empty());
    CHECK(open);

    // Along the bar, the next menu opens by itself.
    Click("toggleMenu(\"file\")");
    window.SendTestCursor(Center(Find("toggleMenu(\"edit\")")));
    Settle();
    CHECK(Get<std::string>("data.openMenu") == "edit");
}

TEST_CASE_FIXTURE(EditorWindow, "The view goes without perspective and back, and the scene keeps it as the game's")
{
    const auto run = [&](const std::string &menu, const std::string &item)
    {
        Click("toggleMenu(\"" + menu + "\")");
        Click("runMenuItem(\"" + item + "\")");
    };
    const Camera &camera = *editor.GetCamera();
    REQUIRE_FALSE(camera.IsOrthographic());
    run("view", "perspective");
    CHECK(camera.IsOrthographic());
    CHECK(Get<bool>("data.viewMoved"));
    run("tools", "gameCamera");
    CHECK(Get<std::string>("data.scene.error") == "");
    CHECK(Get<bool>("data.scene.hasCamera"));
    CHECK_FALSE(Get<bool>("data.viewMoved"));
    run("view", "perspective");
    CHECK_FALSE(camera.IsOrthographic());
    run("view", "resetView");
    CHECK_MESSAGE(camera.IsOrthographic(), "the scene now opens the way its game does");
    run("tools", "noGameCamera");
    CHECK_FALSE(Get<bool>("data.scene.hasCamera"));
    run("edit", "undo");
    CHECK(Get<bool>("data.scene.hasCamera"));
}

TEST_CASE_FIXTURE(EditorWindow, "Every handler on every page exists")
{
    sol::table methods = Get<sol::table>("methods");
    auto checkPage = [&]()
    {
        for (const auto &[element, handlers] : page.GetEventHandlers())
        {
            for (const auto &[event, handler] : handlers)
            {
                const std::string name = handler.substr(0, handler.find('('));
                CHECK_MESSAGE(methods[name].get_type() == sol::type::function, event, " runs a missing ", handler);
            }
        }
    };
    for (const std::string tab : {"game", "modules", "scene"})
    {
        Click("setSceneSidebarTab('" + tab + "')");
        checkPage();
    }
    Click(SelectFirstObject());
    checkPage();
    Click("showInspectorTab('light')");
    checkPage();
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('preset')");
    checkPage();
    Click("showEffectChoices('effect')");
    checkPage();
    Click("addEffect(\"Lens\")");
    checkPage();
    Click("toggleMenu(\"view\")");
    checkPage();
    Click("runMenuItem(\"viewUI\")");
    checkPage();
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewTables\")");
    checkPage();
}

TEST_CASE_FIXTURE(EditorWindow, "Side panels leave room for the scene in a narrow window")
{
    window.SetSimulatedPixelRatio(2.5f); // 640 units wide
    Settle();
    const Box scene = Find("onViewportClick($event)");
    CHECK(scene.width >= window.GetFramebufferSize().x / 5);
}

TEST_CASE_FIXTURE(EditorWindow, "The wheel scrolls a long object list")
{
    const std::string first = SelectFirstObject();
    window.SendTestCursor(Center(Find(first)));
    window.SendTestScroll({0.0f, -2.0f});
    Settle();
    CHECK(Get<int>("data.firstEntity") == 2);
    CHECK_FALSE(Has(first));
    window.SendTestScroll({0.0f, 10.0f});
    Settle();
    CHECK(Has(first));
}

TEST_CASE_FIXTURE(EditorWindow, "The object list stays in place while the scene changes")
{
    TemporaryDirectory folder("imhotep-editor-window");
    OpenVaporQube(folder.Path() / "Scene.yaml", "SkyBackground");
    const auto listTop = [&]() { return Find(SelectFirstObject()).y; };
    const int before = listTop();
    CHECK_FALSE(Has("undoScene"));
    CHECK_FALSE(Has("discardAndOpenScene"));

    Drag("sunPos.x", 0.5f, 0.8f);
    CHECK(listTop() == before);
    Click("undoScene");
    CHECK(Has("redoScene"));
    CHECK(listTop() == before);
    Click("redoScene");
    Click("saveScene");
    CHECK_FALSE(Has("discardAndNewScene"));
    CHECK(listTop() == before);
}

TEST_CASE_FIXTURE(EditorWindow, "A long path wraps while it is typed, so its end and the buttons stay in place")
{
    State()->SetValue("data.scene.path", std::string("../res/games/vaporqube/scenes/Scene.yaml"));
    Settle();
    const Box unfocused = Find("focusInput('data.scene.path')");
    const Box save = Find("saveScene");
    Click("focusInput('data.scene.path')");
    REQUIRE(Get<std::string>("data.focusedField") == "data.scene.path");
    CHECK(Find("focusInput('data.scene.path')").height == unfocused.height);
    CHECK(Find("saveScene").y == save.y);
}

TEST_CASE_FIXTURE(EditorWindow, "Play uses the configuration shown, without Use Configuration first")
{
    Click("setSceneSidebarTab('game')");
    const auto config = Get<std::string>("data.play.configPath");
    State()->SetValue("data.play.configPath", std::string("missing.yaml"));
    Click("playInWindow");
    CHECK_FALSE(Get<bool>("data.play.running"));
    CHECK(Get<std::string>("data.play.status") == doctest::Contains("missing.yaml"));

    State()->SetValue("data.play.configPath", config);
    Click("playInWindow");
    CAPTURE(Get<std::string>("data.play.status"));
    CHECK(Get<bool>("data.play.running"));
    CHECK(Get<std::string>("data.play.selectedConfig") == config);
    Click("stopPlay");
    CHECK_FALSE(Get<bool>("data.play.running"));
}

TEST_CASE_FIXTURE(EditorWindow, "A game in its own folder opens, changes, saves and plays there, and leaves again")
{
    namespace fs = std::filesystem;
    TemporaryDirectory folder("imhotep-editor-window");
    const fs::path game = fs::canonical(folder.Path()) / "my game";
    fs::copy("../examples/game-folder", game, fs::copy_options::recursive);
    fs::copy_file("../res/textures/placeholders/crate.png", game / "box.png");
    fs::create_directories(game / "shaders/effects");
    WriteFile(game / "shaders/effects/Dim.shader",
              "// Dim: darkens the picture\n#shader vertex\n#version 330 core\n#include \"../include/FullScreen.glsl\"\n"
              "#shader fragment\n#version 330 core\nuniform sampler2D picture;\nin vec2 uv;\nout vec4 FragColor;\n"
              "uniform float amount = 0.5; // { label = \"Amount\", min = 0, max = 1 }\n"
              "void main() { FragColor = vec4(texture(picture, uv).rgb * amount, 1.0); }\n");
    const auto engineConfig = Get<std::string>("data.play.configPath");
    const auto open = [&](const fs::path &path)
    {
        Click("setSceneSidebarTab('scene')");
        State()->SetValue("data.scene.path", path.string());
        Click("openScene");
    };

    // The folder opens the scene that the game starts with, from the game's files and the engine's.
    open(game);
    CHECK(Get<std::string>("data.scene.error") == "");
    REQUIRE(Get<std::string>("data.scene.currentPath") == (game / "scenes/Main.yaml").generic_string());
    CHECK(Names() == "Light Floor Cube Spinner ");
    CHECK(Get<std::string>("data.play.gamePath") == game.generic_string());
    CHECK(Get<std::string>("data.play.configPath") == "conf/settings.yaml");
    Select("Spinner");
    CHECK_MESSAGE(Get<std::string>("data.scene.shaderProblem") == "", "the game's shader found no engine include");
    CHECK(Has("grabControl(\"degreesPerTick\")", "mousedown")); // Its script's own slider.

    // Its effects are listed beside the engine's, and draw.
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('effect')");
    CHECK(Has("addEffect(\"Bloom\")"));
    const std::string plain = Picture();
    Click("addEffect(\"Dim\")");
    CHECK(Setting("amount") == "0.50");
    CHECK(Get<std::string>("data.controls.error") == "");
    CHECK(Picture() != plain);

    // Its pictures are listed beside the engine's, and show.
    State()->SetValue("data.scene.objectName", std::string("Box"));
    Click("addSceneObject");
    Select("Box");
    Click("showInspectorTab('object')");
    Click("setAssignmentMode('picture')");
    const std::string without = Picture();
    Click("choosePicture(\"box.png\")");
    CHECK(Get<std::string>("data.scene.error") == "");
    CHECK(Setting("picture/picture") == "box.png");
    CHECK(Picture() != without);

    // Its pages are its own.
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewUI\")");
    CHECK(Get<std::string>("data.ui.error") == "");
    CHECK(Get<std::string>("data.ui.page") == (game / "ui/templates/hud.html").generic_string());
    CHECK(Get<bool>("data.ui.sceneOpen"));
    std::string pages;
    for (const auto &[index, entry] : Get<sol::table>("data.ui.pages"))
    {
        pages += entry.as<sol::table>()["name"].get<std::string>() + " ";
    }
    CHECK(pages == "hud ");
    ClickCode("body");
    Type("<!-- lorem -->");
    Key("S", InputMods::Super);
    CHECK(ReadFile(game / "ui/templates/hud.html") == doctest::Contains("<!-- lorem -->"));
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewScene\")");

    Click("saveScene");
    CHECK(ReadFile(game / "scenes/Main.yaml") == doctest::Contains("effect: Dim"));
    Click("setSceneSidebarTab('game')");
    Click("playInWindow");
    CAPTURE(Get<std::string>("data.play.status"));
    CHECK(Get<bool>("data.play.running"));
    Click("stopPlay");

    // A new scene goes into the game's folder.
    Click("setSceneSidebarTab('scene')");
    State()->SetValue("data.scene.name", std::string("Second"));
    Click("newScene");
    CHECK(Get<std::string>("data.scene.path") == (game / "scenes/Second.yaml").generic_string());
    Click("saveSceneAs");
    CHECK(fs::exists(game / "scenes/Second.yaml"));

    // A copy outside keeps finding the game's files, and plays with them.
    State()->SetValue("data.scene.path", (folder.Path() / "copy.yaml").string());
    Click("saveSceneAs");
    CHECK(Get<std::string>("data.play.gamePath") == game.generic_string());
    Click("setSceneSidebarTab('game')");
    Click("playInWindow");
    CAPTURE(Get<std::string>("data.play.status"));
    CHECK(Get<bool>("data.play.running"));
    Click("stopPlay");

    // One that can't be opened changes nothing.
    open(folder.Path() / "none.yaml");
    CHECK(Get<std::string>("data.scene.error") != "");
    CHECK(Get<std::string>("data.play.gamePath") == game.generic_string());

    // The engine's scenes find only the engine's files again.
    open("../res/scenes/EditorTest.yaml");
    CHECK(Get<std::string>("data.scene.error") == "");
    CHECK(Get<std::string>("data.play.gamePath") == "");
    CHECK(Get<std::string>("data.play.configPath") == engineConfig);
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('effect')");
    CHECK(Has("addEffect(\"Bloom\")"));
    CHECK_FALSE(Has("addEffect(\"Dim\")"));
}

TEST_CASE_FIXTURE(EditorWindow, "A shader that can't place or color its objects is found, with what to change")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto problem = [&](const std::string &name, const std::string &place, const std::string &color)
    {
        const auto path = folder.Path() / (name + ".shader");
        WriteFile(path, "#shader vertex\n#version 330 core\nlayout (location = 0) in vec3 aPos;\n" + place +
                            "uniform mat4 view;\nuniform mat4 projection;\n"
                            "void main() { gl_Position = projection * view * model * vec4(aPos, 1.0); }\n"
                            "#shader fragment\n#version 330 core\nout vec4 FragColor;\n" + color +
                            "void main() { FragColor = objectColor; }\n");
        return RenderSystem::FindShaderProblem(RenderComponent(path.string(), "../res/models/cube.obj"));
    };
    const std::string attribute = "layout (location = 4) in mat4 model;\n";
    CHECK(problem("Old", "uniform mat4 model;\n", "uniform vec4 objectColor;\n") ==
          doctest::Contains("Old.shader can't draw its objects, so they are pink: it expects the uniform model"));
    CHECK(problem("OldColor", attribute, "uniform vec4 objectColor;\n") == doctest::Contains("the uniform objectColor"));
    CHECK(problem("OwnColor", attribute, "uniform vec4 objectColor = vec4(1.0);\n").empty());
    for (const std::string shader : {"Basic", "Lighting", "OutlinedCube"})
    {
        CHECK(RenderSystem::FindShaderProblem(
                  RenderComponent("../res/shaders/" + shader + ".shader", "../res/models/cube.obj")).empty());
    }
}

TEST_CASE_FIXTURE(EditorWindow, "An object whose shader can't draw it shows in pink, and is itself again with a good shader")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Old.shader";
    WriteFile(path, "#shader vertex\n#version 330 core\nlayout (location = 0) in vec3 aPos;\nuniform mat4 model;\n"
                    "uniform mat4 view;\nuniform mat4 projection;\n"
                    "void main() { gl_Position = projection * view * model * vec4(aPos, 1.0); }\n"
                    "#shader fragment\n#version 330 core\nout vec4 FragColor;\nuniform vec4 objectColor;\n"
                    "void main() { FragColor = objectColor; }\n");
    OpenCopy(folder.Path() / "Scene.yaml", "../res/scenes/EditorTest.yaml");
    const auto pictureWith = [&](const std::string &shader)
    {
        Registry::GetInstance().ForEach<RenderComponent>([&](EntityID, RenderComponent &object)
        {
            object.shader = ResourceManager::GetInstance().GetShader(shader);
        });
        return Picture();
    };
    const std::string good = pictureWith("../res/shaders/Basic.shader");
    const std::string pink = pictureWith("../res/shaders/BrokenShader.shader");
    CHECK(good != pink);
    CHECK_MESSAGE(pictureWith(path.string()) == pink, "a shader that draws nothing must not leave its object invisible");
    CHECK(pictureWith("../res/shaders/Basic.shader") == good);
}

TEST_CASE_FIXTURE(EditorWindow, "A shader that misses what Object.glsl gives says where to get it")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Light.shader";
    WriteFile(path, "#shader vertex\n#version 330 core\nlayout (location = 0) in vec3 aPos;\nflat out vec4 lightColor;\n"
                    "void main() { lightColor = vec4(1.0); gl_Position = vec4(aPos, 1.0); }\n"
                    "#shader fragment\n#version 330 core\nout vec4 FragColor;\nflat in vec3 lightColor;\n"
                    "void main() { FragColor = vec4(lightColor, 1.0); }\n");
    std::string error;
    try
    {
        Shader shader(path.string());
    }
    catch (const std::exception &failure)
    {
        error = failure.what();
    }
    CHECK(error == doctest::Contains("gets lightColor from #include \"include/Object.glsl\""));
}

TEST_CASE_FIXTURE(EditorWindow, "Without changes, the editor closes at once")
{
    SUBCASE("window button")
    {
        window.CloseWindow();
        Settle();
    }
    SUBCASE("Escape") { Key("ESCAPE"); }
    SUBCASE("shortcut") { Key("Q", InputMods::Control); }
    SUBCASE("File menu")
    {
        Click("toggleMenu(\"file\")");
        Click("runMenuItem(\"quit\")");
    }
    CHECK_FALSE(open);
}

TEST_CASE_FIXTURE(EditorWindow, "With changes, the editor asks and can quit without saving")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    EditCopyOfScene(path);
    const std::string saved = ReadFile(path);

    window.CloseWindow();
    Settle();
    REQUIRE(open);
    REQUIRE(Get<bool>("data.quitDialog"));

    // Cancel, by key and by button, goes back to the edited scene.
    Key("ESCAPE");
    CHECK_FALSE(Get<bool>("data.quitDialog"));
    Key("ESCAPE");
    CHECK(Get<bool>("data.quitDialog"));
    Click("cancelQuit");
    CHECK_FALSE(Get<bool>("data.quitDialog"));
    CHECK(Get<bool>("data.scene.dirty"));

    Click("toggleMenu(\"file\")");
    Click("runMenuItem(\"quit\")");
    SUBCASE("without saving")
    {
        Click("quitWithoutSaving");
        CHECK_FALSE(open);
        CHECK(ReadFile(path) == saved);
    }
    SUBCASE("saving first")
    {
        Click("saveAndQuit");
        CHECK_FALSE(open);
        CHECK(ReadFile(path) != saved);
    }
    SUBCASE("a failed save keeps the editor open and says why")
    {
        std::filesystem::remove_all(folder.Path());
        Click("saveAndQuit");
        CHECK(open);
        CHECK(Get<bool>("data.quitDialog"));
        CHECK_FALSE(Get<std::string>("data.scene.error").empty());
        Click("quitWithoutSaving");
        CHECK_FALSE(open);
    }
}

TEST_CASE_FIXTURE(EditorWindow, "A script's slider changes the scene view while it moves, as one undo step, at 1x and 2x")
{
    // The scene's path shows in the side panel. macOS has long names in it, which once ran out over the scene.
    TemporaryDirectory folder("a-folder-with-a-name-much-wider-than-the-side-panel");
    for (const float ratio : {1.0f, 2.0f})
    {
        CAPTURE(ratio);
        window.SetSimulatedPixelRatio(ratio);
        Settle();
        const auto path = folder.Path() / ("Scene" + std::to_string(static_cast<int>(ratio)) + ".yaml");
        OpenVaporQube(path, "SkyBackground");
        REQUIRE(Get<std::string>("data.scene.assignmentMode") == "settings");
        const bool pictures = ratio == 1.0f; // They take long to draw in software, and one size is enough.
        const std::string before = pictures ? Picture() : "";

        // The first move makes the scene dirty, which adds buttons to the page and renumbers its elements. The drag goes on.
        REQUIRE_FALSE(Get<bool>("data.scene.dirty"));
        Drag("sunPos.y", 0.6f, 0.8f);
        CHECK(std::stod(Setting("sunPos.y")) == doctest::Approx(0.8).epsilon(0.02));
        const std::string moved = Setting("sunPos.y");
        CHECK((!pictures || Picture() != before));

        // Past the end of the slider and off the panel, it stays at its end.
        Drag("sunRadius", 0.24f, 2.5f);
        CHECK(Setting("sunRadius") == "0.50");

        Key("Z", InputMods::Control);
        CHECK(Setting("sunRadius") == "0.12");
        CHECK(Setting("sunPos.y") == moved);
        Click("saveScene");
        CHECK(ReadFile(path) == doctest::Contains("sunPos.y: " + moved));

        Key("Z", InputMods::Control);
        CHECK(Setting("sunPos.y") == "0.60");
        CHECK((!pictures || Picture() == before));
        Key("Y", InputMods::Control);
        Click("resetControl(\"sunPos.y\")");
        CHECK(Setting("sunPos.y") == "0.60");
        CHECK((!pictures || Picture() == before));
        Click("saveScene");
        CHECK(ReadFile(path) != doctest::Contains("sunPos.y"));
    }
}

TEST_CASE_FIXTURE(EditorWindow, "The grid's colors have sliders, and going back brings today's look")
{
    TemporaryDirectory folder("imhotep-editor-window");
    OpenVaporQube(folder.Path() / "Scene.yaml", "TiledBackground");
    const std::string today = Picture();
    Click("showControlGroup(\"Colors\")");
    std::vector<std::string> pictures{today};
    for (const std::string color : {"minorLineColor.r", "majorLineColor.g"})
    {
        CAPTURE(color);
        Drag(color, 0.05f, 0.95f);
        CHECK(std::stod(Setting(color)) > 0.8);
        pictures.push_back(Picture());
        CHECK(pictures.back() != pictures[pictures.size() - 2]);
    }
    CHECK(Get<std::string>("data.scene.error").empty());
    Click("undoScene");
    Click("undoScene");
    CHECK(Picture() == today);
}

TEST_CASE_FIXTURE(EditorWindow, "Settings can be chosen, typed and scrolled")
{
    TemporaryDirectory folder("imhotep-editor-window");
    OpenVaporQube(folder.Path() / "Scene.yaml", "TiledBackground");
    const std::string folds = Picture();
    Click("chooseControl(\"terrain=peaks\")");
    CHECK(Setting("terrain") == "peaks");
    CHECK(Setting("mountainHeight") == "200");
    CHECK(Picture() != folds);

    const auto typeOver = [&](const std::string &key, const std::string &text)
    {
        Click("editControl(\"" + key + "\")");
        Key("A", InputMods::Control);
        Type(text);
        Key("ENTER");
    };
    typeOver("mountainHeight", "620");
    CHECK(Setting("mountainHeight") == "620");
    CHECK(Get<std::string>("data.focusedField").empty());

    typeOver("mountainHeight", "tall");
    CHECK(Setting("mountainHeight") == "620");
    CHECK(Get<std::string>("data.controls.error") == doctest::Contains("needs a number"));
    CHECK(Get<std::string>("data.focusedField") == "data.controls.text");

    Click("showControlGroup(\"Valley\")");
    CHECK_FALSE(Has("editControl(\"mountainHeight\")"));
    const auto valley = Center(Find("grabControl(\"mountainSideOffsetX\")", "mousedown"));
    window.SendTestCursor(valley);
    window.SendTestScroll({0.0f, -1.0f});
    Settle();
    CHECK_FALSE(Has("grabControl(\"mountainSideOffsetX\")", "mousedown"));
    Click("scrollControls(-1)");
    CHECK(Has("grabControl(\"mountainSideOffsetX\")", "mousedown"));

    Select("FlyingProps");
    typeOver("models", "cube.obj, bunny.obj");
    CHECK(Setting("models") == "cube.obj,bunny.obj");
    typeOver("models", "cube.obj, dragon.obj");
    CHECK(Get<std::string>("data.controls.error") == doctest::Contains("dragon.obj"));

    // An object without settings goes back to the other tabs.
    Select("light");
    CHECK(Get<std::string>("data.scene.assignmentMode") == "mesh");
    CHECK(Has("assignSceneMesh"));
}

TEST_CASE_FIXTURE(EditorWindow, "The selected object can be deleted and brought back")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    OpenCopy(path, "../res/scenes/EditorTest.yaml");
    const std::string all = Picture();
    Key("DELETE");
    CHECK_MESSAGE(Names() == "Light Cube1 Cube2 Cube3 ", "with nothing selected, there is nothing to delete");

    const std::vector<std::string> ways = {"button", "menu", "DELETE", "BACKSPACE"};
    for (const std::string &way : ways)
    {
        CAPTURE(way);
        Select("Cube2");
        if (way == "button")
        {
            Click("deleteObject");
        }
        else if (way == "menu")
        {
            Click("toggleMenu(\"edit\")");
            Click("runMenuItem(\"delete\")");
        }
        else
        {
            Key(way);
        }
        CHECK(Names() == "Light Cube1 Cube3 ");
        CHECK(Get<std::string>("data.selectedEntityName").empty());
        CHECK((way != "button" || Picture() != all));
        Key("Z", InputMods::Control);
        CHECK(Names() == "Light Cube1 Cube2 Cube3 ");
        CHECK_MESSAGE(Get<std::string>("data.selectedEntityName") == "Cube2", "undo must show what it brought back");
    }

    // The keys belong to a text field while one is open.
    Click("focusInput('data.inspector.posX')");
    Key("BACKSPACE");
    Key("DELETE");
    CHECK(Names() == "Light Cube1 Cube2 Cube3 ");
    Type("7");
    Key("ESCAPE");
    CHECK_MESSAGE(open, "Escape leaves the field, not the editor");
    CHECK(Get<std::string>("data.focusedField").empty());

    // A lamp that others use stays, and the editor says who needs it.
    Select("Light");
    Click("deleteObject");
    CHECK(Names() == "Light Cube1 Cube2 Cube3 ");
    CHECK(Get<std::string>("data.scene.error") == doctest::Contains("'Cube1' uses 'Light' as its light"));

    Select("Cube3");
    Click("deleteObject");
    Click("saveScene");
    CHECK(ReadFile(path) != doctest::Contains("Cube3"));
}

TEST_CASE_FIXTURE(EditorWindow, "The selected object can be renamed, and stays selected through undo")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    OpenCopy(path, "../res/scenes/EditorTest.yaml");
    const auto rename = [&](const std::string &name)
    {
        Key("A", InputMods::Control);
        Type(name);
        Key("ENTER");
    };
    Select("Light");
    Key("F2");
    REQUIRE(Get<std::string>("data.focusedField") == "data.objectName");
    rename("Cube1");
    CHECK(Get<std::string>("data.scene.error") == doctest::Contains("already exists"));
    CHECK_MESSAGE(Get<std::string>("data.focusedField") == "data.objectName", "a refused name can be corrected");
    rename("Lamp");
    CHECK(Names() == "Lamp Cube1 Cube2 Cube3 ");
    CHECK(Get<std::string>("data.selectedEntityName") == "Lamp");
    CHECK(Get<std::string>("data.scene.error").empty());
    Key("Z", InputMods::Control);
    CHECK(Get<std::string>("data.selectedEntityName") == "Light");
    Key("Y", InputMods::Control);
    CHECK(Get<std::string>("data.selectedEntityName") == "Lamp");

    // Save takes a name that is still being typed, as it takes a setting. Escape forgets it.
    Click("editObjectName");
    Type("2");
    Click("saveScene");
    CHECK(YAML::LoadFile(path.string())["scene"]["objects"][1]["components"][0]["light"].as<std::string>() == "Lamp2");
    Click("toggleMenu(\"edit\")");
    Click("runMenuItem(\"rename\")");
    Type("3");
    Key("ESCAPE");
    CHECK(Get<std::string>("data.selectedEntityName") == "Lamp2");
    CHECK_FALSE(Get<bool>("data.scene.dirty"));

    OpenVaporQube(folder.Path() / "VaporQube.yaml", "GameGrid");
    Click("editObjectName");
    rename("Board");
    CHECK(Get<std::string>("data.scene.error") == doctest::Contains("GameGrid.lua"));
}

TEST_CASE_FIXTURE(EditorWindow, "The scene view turns, slides and zooms with the mouse, and goes back, at 1x and 2x")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    OpenCopy(path, "../res/scenes/EditorTest.yaml");
    const std::string saved = ReadFile(path);
    for (const float ratio : {1.0f, 2.0f})
    {
        CAPTURE(ratio);
        window.SetSimulatedPixelRatio(ratio);
        Settle();
        const std::string home = Picture();
        const Box view = Find("onViewportClick($event)");
        const glm::vec2 empty = glm::vec2(view.x + view.width * 0.3f, view.y + view.height * 0.2f) / window.GetPixelRatio();
        CHECK_FALSE(Has("resetView"));

        DragMouse(empty, empty + glm::vec2(60.0f, 40.0f), MouseButtons::Left);
        const std::string turned = Picture();
        CHECK(turned != home);
        DragMouse(empty, empty + glm::vec2(60.0f, 40.0f), MouseButtons::Right);
        const std::string slid = Picture();
        CHECK(slid != turned);
        window.SendTestScroll({0.0f, 3.0f});
        Settle();
        CHECK(Picture() != slid);
        CHECK_MESSAGE(Get<int>("data.firstEntity") == 0, "the wheel over the scene must leave the list alone");
        CHECK_MESSAGE(!Get<bool>("data.scene.dirty"), "looking around must not change the scene");
        CHECK_FALSE(Get<bool>("data.scene.canUndo"));

        Click("resetView");
        CHECK(Picture() == home);
        CHECK_FALSE(Has("resetView"));

        Select("Cube3");
        const std::string selected = Picture();
        Key("F");
        CHECK(Picture() != selected);
        Key("HOME");
        CHECK(Picture() == selected);

        // A drag keeps the selection. A click on nothing ends it.
        DragMouse(empty, empty + glm::vec2(50.0f, 0.0f), MouseButtons::Left);
        CHECK(Get<std::string>("data.selectedEntityName") == "Cube3");
        Key("HOME");
        DragMouse(empty, empty + glm::vec2(1.0f, 1.0f), MouseButtons::Left);
        CHECK(Get<std::string>("data.selectedEntityName").empty());
        CHECK(Picture() == home);
    }
    Click("setSceneSidebarTab('modules')");
    Click("toggleSceneStrict");
    Click("setSceneSidebarTab('scene')");
    Click("saveScene");
    REQUIRE(ReadFile(path) != saved);
    CHECK_MESSAGE(ReadFile(path) != doctest::Contains("amera"), "the view must not go into the scene file");

    // The keys belong to a text field while one is open. A scene opens with its own view.
    Click("focusInput('data.scene.objectName')");
    Type("F");
    Key("F");
    CHECK_FALSE(Get<bool>("data.viewMoved"));
    Key("ENTER");
    Select("Cube1");
    Key("F");
    REQUIRE(Get<bool>("data.viewMoved"));
    Click("openScene");
    CHECK_FALSE(Get<bool>("data.viewMoved"));
}

TEST_CASE_FIXTURE(EditorWindow, "The selected object can be turned by typing degrees, with undo")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    std::filesystem::copy_file("../res/scenes/EditorTest.yaml", path);
    State()->SetValue("data.scene.path", path.string());
    Click("openScene");
    Select("Cube1");
    CHECK(Get<std::string>("data.inspector.rotY") == "0");
    const std::string straight = Picture();
    Click("focusInput('data.inspector.rotY')");
    Key("A", InputMods::Control);
    Type("3");
    Type("0");
    Key("ENTER");
    const std::string turned = Picture();
    CHECK(turned != straight);
    Click("saveScene");
    CHECK(YAML::LoadFile(path.string())["scene"]["objects"][1]["transform"]["rotation"]["y"].as<double>() == 30.0);

    Key("Z", InputMods::Control);
    CHECK_MESSAGE(Get<std::string>("data.inspector.rotY") == "0", "one run of typing must be one step");
    CHECK(Picture() == straight);
    State()->SetValue("data.scene.path", path.string());
    Click("discardAndOpenScene");
    Select("Cube1");
    CHECK(Get<std::string>("data.inspector.rotY") == "30");
    CHECK(Picture() == turned);
}

TEST_CASE_FIXTURE(EditorWindow, "The selected object follows the mouse, by itself, an arrow or a ring, at 1x and 2x")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    std::ofstream(path) << "scene:\n"
                           "  objects:\n"
                           "    - name: Box\n"
                           "      transform: { pos: { x: 0, y: 5, z: 0 }, scale: { x: 2, y: 2, z: 2 } }\n"
                           "      components: [{ type: RenderComponent, shader: Basic.shader, model: cube.obj }]\n"
                           "    - name: Other\n"
                           "      transform: { pos: { x: 4, y: 5, z: 0 } }\n"
                           "      components: [{ type: RenderComponent, shader: Basic.shader, model: cube.obj }]\n";
    State()->SetValue("data.scene.path", path.string());
    Click("openScene");
    REQUIRE(Names() == "Box Other ");
    const auto at = [&](const std::string &field) { return std::stod(Get<std::string>("data.inspector." + field)); };
    for (const float ratio : {1.0f, 2.0f})
    {
        CAPTURE(ratio);
        window.SetSimulatedPixelRatio(ratio);
        Settle();
        // The view opens at height 5, so the box is in its middle.
        const Box view = Find("onViewportClick($event)");
        const glm::vec2 box = Center(view);
        const float unit = view.height / window.GetPixelRatio() / (2.0f * 15.0f * std::tan(glm::radians(22.5f)));
        const glm::vec2 body = box + glm::vec2(20.0f, -15.0f);

        // An object that isn't selected stays, however someone drags over it.
        const std::string home = Picture();
        DragMouse(body, body + glm::vec2(50.0f, 0.0f), MouseButtons::Left);
        CHECK(Get<std::string>("data.selectedEntityName") == "Box");
        CHECK(at("posX") == 0.0);
        CHECK(Get<bool>("data.viewMoved"));
        Key("HOME");
        const std::string selected = Picture();
        CHECK_MESSAGE(selected != home, "the selected object shows its handles");

        DragMouse(body, body + glm::vec2(2.0f, -1.0f) * unit, MouseButtons::Left);
        CHECK(at("posX") == doctest::Approx(2.0).epsilon(0.02));
        CHECK(at("posY") == doctest::Approx(6.0).epsilon(0.02));
        CHECK(at("posZ") == 0.0);
        CHECK_FALSE(Get<bool>("data.viewMoved"));
        CHECK(Picture() != selected);
        Key("Z", InputMods::Control);
        CHECK_MESSAGE(at("posX") == 0.0, "one drag must be one step");
        CHECK(at("posY") == 5.0);
        CHECK_FALSE(Get<bool>("data.scene.canUndo"));
        CHECK(Get<std::string>("data.selectedEntityName") == "Box");
        window.SendTestCursor({0.0f, 0.0f});
        CHECK(Picture() == selected);

        // The arrow to the right.
        const glm::vec2 arrow = box + glm::vec2(115.0f, 0.0f);
        DragMouse(arrow, arrow + glm::vec2(1.5f, 1.0f) * unit, MouseButtons::Left);
        CHECK(at("posX") == doctest::Approx(1.5).epsilon(0.02));
        CHECK(at("posY") == 5.0);
        Key("Z", InputMods::Control);

        // The ring that faces the camera: a quarter to the left.
        DragMouse(box + glm::vec2(56.6f, 56.6f), box + glm::vec2(56.6f, -56.6f), MouseButtons::Left);
        CHECK(at("rotZ") == 90.0);
        CHECK(at("rotX") == 0.0);
        CHECK(at("posX") == 0.0);
        CHECK(at("posY") == 5.0);
        Key("Z", InputMods::Control);
        CHECK(at("rotZ") == 0.0);

        // Alt and Shift are for the view, also from the object.
        for (const int mods : {InputMods::Alt, InputMods::Shift})
        {
            DragMouse(body, body + glm::vec2(60.0f, 0.0f), MouseButtons::Left, mods);
            CHECK(at("posX") == 0.0);
            CHECK(Get<bool>("data.viewMoved"));
            Key("HOME");
        }

        // A click with a shaky hand, a wheel that turns meanwhile, and Escape change nothing.
        DragMouse(body, body + glm::vec2(1.0f, 1.0f), MouseButtons::Left);
        CHECK_FALSE(Get<bool>("data.scene.canUndo"));
        window.SendTestCursor(body);
        window.SendTestMouseButton(body, true);
        window.SendTestCursor(body + glm::vec2(80.0f, 0.0f));
        Settle();
        CHECK(at("posX") > 0.5);
        window.SendTestScroll({0.0f, 3.0f});
        CHECK_FALSE(Get<bool>("data.viewMoved"));
        Key("ESCAPE");
        CHECK(open);
        CHECK(at("posX") == 0.0);
        window.SendTestCursor(body + glm::vec2(120.0f, 0.0f));
        window.SendTestMouseButton(body + glm::vec2(120.0f, 0.0f), false);
        Settle();
        CHECK(at("posX") == 0.0);
        CHECK_FALSE(Get<bool>("data.scene.dirty"));
        CHECK_FALSE(Get<bool>("data.viewMoved"));

        // The key that deletes it, while it is held.
        window.SendTestMouseButton(body, true);
        Key("DELETE");
        CHECK(Names() == "Other ");
        window.SendTestCursor(body + glm::vec2(80.0f, 0.0f));
        window.SendTestMouseButton(body + glm::vec2(80.0f, 0.0f), false);
        Settle();
        Key("Z", InputMods::Control);
        CHECK(Names() == "Box Other ");
        CHECK(at("posX") == 0.0);
        const glm::vec2 empty = glm::vec2(view.x + view.width * 0.2f, view.y + view.height * 0.2f) / window.GetPixelRatio();
        window.SendTestMouseButton(empty, true);
        window.SendTestMouseButton(empty, false);
        Settle();
        CHECK(Get<std::string>("data.selectedEntityName").empty());
        window.SendTestCursor({0.0f, 0.0f});
        CHECK(Picture() == home);
    }

    Select("Box");
    const glm::vec2 body = Center(Find("onViewportClick($event)")) + glm::vec2(20.0f, -15.0f);
    DragMouse(body, body + glm::vec2(50.0f, 0.0f), MouseButtons::Left);
    const std::string x = Get<std::string>("data.inspector.posX");
    CHECK_MESSAGE(x.size() <= 4, "a dragged value must stay short: ", x);
    const glm::vec2 moved = body + glm::vec2(50.0f, 0.0f);
    DragMouse(moved, moved + glm::vec2(40.0f, 0.0f), MouseButtons::Left);
    CHECK(Get<std::string>("data.inspector.posX") != x);
    Key("Z", InputMods::Control);
    CHECK_MESSAGE(Get<std::string>("data.inspector.posX") == x, "the next drag must be a step of its own");
    Click("saveScene");
    CHECK(ReadFile(path) == doctest::Contains("x: " + x));
    CHECK_FALSE(Get<bool>("data.scene.dirty"));
}

TEST_CASE_FIXTURE(EditorWindow, "The sky and ground leave with their scene")
{
    const std::string before = Picture();
    TemporaryDirectory folder("imhotep-editor-window");
    OpenVaporQube(folder.Path() / "Scene.yaml", "SkyBackground");
    CHECK(Picture() != before);
    State()->SetValue("data.scene.path", std::string("../res/scenes/EditorTest.yaml"));
    Click("openScene");
    CHECK(Picture() == before);
}

TEST_CASE_FIXTURE(EditorWindow, "The light of any scene has sliders, with undo, and is saved in the scene")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    std::filesystem::copy_file("../res/scenes/tests/GraphicsDemo.yaml", path);
    State()->SetValue("data.scene.path", path.string());
    Click("openScene");
    const std::string plain = Picture();

    Click("toggleMenu(\"tools\")");
    Click("runMenuItem(\"light\")");
    REQUIRE(Get<std::string>("data.inspectorTab") == "light");
    REQUIRE(Setting("sun.around") == "114");
    REQUIRE(Setting("sun.height") == "30");
    Drag("sun.around", 0.8f, 0.3f);
    CHECK(std::stoi(Setting("sun.around")) == doctest::Approx(-72).epsilon(0.05));
    CHECK_MESSAGE(Setting("sun.height") == "30", "turning the light must keep its height");
    CHECK(Picture() != plain);
    Key("Z", InputMods::Control);
    CHECK_MESSAGE(Setting("sun.around") == "114", "one drag must be one step");
    CHECK_MESSAGE(Get<std::string>("data.inspectorTab") == "light", "undo must not leave the light");
    CHECK(Picture() == plain);

    Click("showControlGroup(\"Surroundings\")");
    Click("editControl(\"exposure\")");
    Key("A", InputMods::Control);
    Type("1.5");
    Key("ENTER");
    CHECK(Setting("exposure") == "1.50");
    CHECK(Picture() != plain);
    Click("saveScene");
    CHECK(ReadFile(path) == doctest::Contains("exposure: 1.50"));
    Click("resetControl(\"exposure\")");
    CHECK(Setting("exposure") == "1.00");
    CHECK(Get<std::string>("data.scene.error").empty());
}

TEST_CASE_FIXTURE(EditorWindow, "Moving the sun in the sky moves a light that follows it")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    WriteFile(path, ReadFile("../res/scenes/tests/GraphicsDemo.yaml") +
                        "\n    - name: \"SkyBackground\"\n      components:\n        - type: \"LuaScript\"\n"
                        "          script: \"scripts/backgrounds/SkyBackground.lua\"\n");
    State()->SetValue("data.scene.path", path.string());
    Click("openScene");
    const auto around = [&]()
    { return SunAngles::FromLight(RenderSystem::GetSunDirection(*editor.GetCamera())).around; };
    CHECK_MESSAGE(around() == doctest::Approx(113.6).epsilon(0.01), "the light must keep its own direction until asked");

    Click("showInspectorTab('light')");
    Click("chooseControl(\"sun.followSky=true\")");
    CHECK(around() == doctest::Approx(0.0).epsilon(0.1));
    CHECK(Setting("sun.height").empty());
    CHECK(Setting("sun.raise") == "0.0");
    Select("SkyBackground");
    const std::string ahead = Picture();
    Drag("sunPos.x", 0.5f, 0.9f);
    CHECK(around() > 10.0f);
    CHECK(Picture() != ahead);
    Key("Z", InputMods::Control);
    CHECK(around() == doctest::Approx(0.0).epsilon(0.1));
    CHECK(Picture() == ahead);

    // Without a sun to follow, the light's own direction counts again.
    Click("showControlGroup(\"Sun\")");
    Drag("sunRadius", 0.24f, -0.5f);
    CHECK(Setting("sunRadius") == "0.00");
    CHECK(around() == doctest::Approx(113.6).epsilon(0.01));
    Click("showInspectorTab('light')");
    CHECK(Setting("sun.height") == "30");
}

TEST_CASE_FIXTURE(EditorWindow, "The sun in the sky stays where it is in the scene when the view turns")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    WriteFile(path, "name: Sky\nenvironment: { sun: { followSky: true } }\nscene:\n  objects:\n"
                    "    - name: \"SkyBackground\"\n      components:\n        - type: \"LuaScript\"\n"
                    "          script: \"scripts/backgrounds/SkyBackground.lua\"\n");
    State()->SetValue("data.scene.path", path.string());
    Click("openScene");
    REQUIRE(Get<std::string>("data.scene.error").empty());

    // The middle of the pixels that are more red than blue, from 0 (left, top) to 1 (right, bottom), or -1 for none
    const auto findSun = [&]()
    {
        std::string png, error;
        REQUIRE_MESSAGE(editor.CaptureFramePNG(true, png, error), error);
        int width = 0, height = 0, channels = 0;
        stbi_set_flip_vertically_on_load(0);
        unsigned char *pixels = stbi_load_from_memory(reinterpret_cast<const unsigned char *>(png.data()),
                                                      static_cast<int>(png.size()), &width, &height, &channels, 3);
        stbi_set_flip_vertically_on_load(1); // As the engine sets it for textures
        REQUIRE(pixels);
        glm::dvec3 sum(0.0);
        for (int i = 0; i < width * height; ++i)
        {
            if (pixels[i * 3] > pixels[i * 3 + 2])
            {
                sum += glm::dvec3(i % width / double(width), i / width / double(height), 1.0);
            }
        }
        stbi_image_free(pixels);
        return sum.z == 0.0 ? glm::dvec2(-1.0) : glm::dvec2(sum) / sum.z;
    };
    const auto light = [&]()
    {
        RenderSystem::SetSkyInWorld(true); // As the scene view does while it draws
        const glm::vec3 direction = RenderSystem::GetSunDirection(*editor.GetCamera());
        RenderSystem::SetSkyInWorld(false);
        return direction;
    };

    const glm::dvec2 home = findSun();
    const glm::vec3 homeLight = light();
    CHECK(home.x == doctest::Approx(0.5).epsilon(0.02));
    const Box view = Find("onViewportClick($event)");
    const glm::vec2 middle = Center(view);
    DragMouse(middle, middle + glm::vec2(30.0f, 0.0f), MouseButtons::Left);
    const float turned = std::atan2(editor.GetCamera()->front.x, -editor.GetCamera()->front.z);
    REQUIRE(std::abs(turned) > 0.05f);
    const double across = 0.5 - 0.5 * std::tan(turned) * editor.GetCamera()->Projection[0][0];
    CHECK(findSun().x == doctest::Approx(across).epsilon(0.03));
    CHECK_MESSAGE(glm::distance(light(), homeLight) < 1e-4f, "the light must stay too");
    CHECK(glm::distance(RenderSystem::GetSunDirection(*editor.GetCamera()), homeLight) > 0.05f);

    // All the way around, it comes by once.
    int seen = 0, turns = 0;
    for (bool before = true; turns < 60; ++turns)
    {
        DragMouse(middle, middle + glm::vec2(100.0f, 0.0f), MouseButtons::Left);
        const bool now = findSun().x >= 0.0;
        seen += now && !before ? 1 : 0;
        before = now;
        if (seen > 0)
        {
            break;
        }
    }
    CHECK(seen == 1);
    CHECK_MESSAGE(std::abs(std::atan2(editor.GetCamera()->front.x, -editor.GetCamera()->front.z)) < 0.8f,
                  "the sun must not show behind the scene's camera");
    Key("HOME");
    DragMouse(middle, middle + glm::vec2(0.0f, 20.0f), MouseButtons::Left);
    CHECK(findSun().y < home.y - 0.05);
    Key("HOME");
    CHECK(glm::distance(findSun(), home) < 1e-6);
}

TEST_CASE_FIXTURE(EditorWindow, "An object whose script puts its things in their own places has no handles, others do")
{
    TemporaryDirectory folder("imhotep-editor-window");
    OpenVaporQube(folder.Path() / "Scene.yaml", "FlyingProps");
    const glm::vec2 middle = Center(Find("onViewportClick($event)"));
    const std::string hint = "This object's script decides";
    CHECK_FALSE(Get<bool>("data.scene.placedByScript"));
    CHECK(ReactiveUI::GetInstance().GetRenderedHTML() != doctest::Contains(hint));
    for (const char *object : {"GameGrid", "SkyBackground", "TiledBackground"})
    {
        CAPTURE(object);
        Select(object);
        CHECK(Get<bool>("data.scene.placedByScript"));
    }
    const std::string ground = Picture();
    Select("SkyBackground");
    CHECK_MESSAGE(Picture() == ground, "neither may show handles, and nothing else tells them apart in the view");

    // Dragging the board turns the view, and nothing in the scene changes.
    Select("GameGrid");
    CHECK(ReactiveUI::GetInstance().GetRenderedHTML() == doctest::Contains(hint));
    DragMouse(middle, middle + glm::vec2(40.0f, 0.0f), MouseButtons::Left);
    CHECK(Get<bool>("data.viewMoved"));
    CHECK_FALSE(Get<bool>("data.scene.dirty"));
    CHECK(Get<std::string>("data.inspector.posX") == "0");
    Key("HOME");

    Select("light");
    CHECK_FALSE(Get<bool>("data.scene.placedByScript"));
}

TEST_CASE_FIXTURE(EditorWindow, "VaporQube's board, blocks and flying shapes show, and never get into its scene")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    OpenVaporQube(path, "FlyingProps");
    CHECK_MESSAGE(Get<std::string>("data.controls.error").empty(), Get<std::string>("data.controls.error"));
    CHECK(Get<sol::table>("data.entities").size() == 5);
    // 5 authored; 66 border blocks; 6 landed pieces of 4; a falling piece and its landing place of 5 each; 24 shapes.
    Registry &registry = Registry::GetInstance();
    CHECK(registry.GetEntityCount() == 5 + 66 + 24 + 10 + 24);
    const std::string before = Picture();

    // A click on a block of the board selects the object whose script made it.
    const Box scene = Find("onViewportClick($event)");
    const glm::vec2 border = glm::vec2(scene.x + scene.width / 2.0f, scene.y + scene.height - 10.0f) / window.GetPixelRatio();
    window.SendTestCursor(border);
    window.SendTestMouseButton(border, true);
    window.SendTestMouseButton(border, false);
    Settle();
    CHECK(Get<std::string>("data.selectedEntityName") == "GameGrid");
    CHECK_MESSAGE(Picture() != before, "what is selected must have an outline");

    Select("FlyingProps");
    CHECK_MESSAGE(Picture() == before, "looking at an object must not change what its script shows");
    Drag("maxProps", 0.24f, 0.05f);
    const int most = std::stoi(Setting("maxProps"));
    CHECK(registry.GetEntityCount() == 5 + 66 + 24 + 10 + most);
    Click("saveScene");
    CHECK(YAML::LoadFile(path.string())["scene"]["objects"].size() == 5);
    CHECK(ReadFile(path) == doctest::Contains("maxProps: " + std::to_string(most)));
    Key("Z", InputMods::Control);
    CHECK(registry.GetEntityCount() == 5 + 66 + 24 + 10 + 24);
    CHECK_MESSAGE(Picture() == before, "the same settings must show the same shapes in the same places");

    State()->SetValue("data.scene.path", std::string("../res/scenes/EditorTest.yaml"));
    Click("discardAndOpenScene");
    CHECK(registry.GetEntityCount() == Get<sol::table>("data.entities").size());
}

TEST_CASE_FIXTURE(EditorWindow, "What scripts show can be picked, dragged, looked at, deleted and brought back with its object")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    OpenVaporQube(path, "FlyingProps");
    Registry &registry = Registry::GetInstance();
    const std::string original = ReadFile(path);
    const auto everything = registry.GetEntityCount();
    const auto at = [&](const std::string &field) { return std::stod(Get<std::string>("data.inspector." + field)); };
    const auto inWindow = [&](const glm::vec3 &place)
    {
        const Box view = Find("onViewportClick($event)");
        const Camera &camera = *editor.GetCamera();
        const glm::vec4 clip = camera.Projection *
                               glm::lookAt(camera.transform.Pos, camera.transform.Pos + camera.front, camera.up) *
                               glm::vec4(place, 1.0f);
        const glm::vec2 across = glm::vec2(clip.x, -clip.y) / clip.w * 0.5f + 0.5f;
        return (glm::vec2(view.x, view.y) + across * glm::vec2(view.width, view.height)) / window.GetPixelRatio();
    };

    // The view turns around the board, not around the shapes far behind it.
    const glm::vec2 left = inWindow({9.0f, 10.0f, 0.0f});
    DragMouse(left, left + glm::vec2(60.0f, 0.0f), MouseButtons::Right, InputMods::Shift);
    Key("HOME");
    Select("GameGrid");
    Key("F");
    CHECK_MESSAGE(glm::distance(inWindow({9.0f, 19.0f, 0.0f}), Center(Find("onViewportClick($event)"))) < 60.0f,
                  "looking at the board must show its middle");
    Key("HOME");

    // Pressing on a flying shape of the selected object drags that object, and all its shapes with it.
    const std::string before = Picture();
    Select("FlyingProps");
    EntityID shape = ENTITY_NULL;
    for (EntityID id = 0; id < registry.GetNextEntityID() && shape == ENTITY_NULL; ++id)
    {
        // One that nothing covers
        if (registry.IsEntityAlive(id) && registry.HasComponent<WorldTransform>(id) &&
            registry.GetComponent<WorldTransform>(id).matrix[3].z < -20.0f)
        {
            const glm::vec2 place = inWindow(glm::vec3(registry.GetComponent<WorldTransform>(id).matrix[3]));
            window.SendTestCursor(place);
            window.SendTestMouseButton(place, true);
            window.SendTestMouseButton(place, false);
            Settle();
            shape = Get<std::string>("data.selectedEntityName") == "FlyingProps" ? id : ENTITY_NULL;
            Select("FlyingProps");
        }
    }
    REQUIRE(shape != ENTITY_NULL);
    const glm::vec3 place(registry.GetComponent<WorldTransform>(shape).matrix[3]);
    const double x = at("posX");
    DragMouse(inWindow(place), inWindow(place) + glm::vec2(40.0f, 0.0f), MouseButtons::Left);
    CHECK(at("posX") > x + 0.5);
    REQUIRE(editor.RunFrame());
    CHECK(registry.GetComponent<WorldTransform>(shape).matrix[3].x == doctest::Approx(place.x + at("posX") - x).epsilon(0.02));
    CHECK_MESSAGE(glm::distance(inWindow(glm::vec3(registry.GetComponent<WorldTransform>(shape).matrix[3])),
                                inWindow(place) + glm::vec2(40.0f, 0.0f)) < 2.0f, "the shape must stay under the mouse");
    CHECK(registry.GetEntityCount() == everything);
    Key("Z", InputMods::Control);
    CHECK(at("posX") == doctest::Approx(x));

    // Deleting an object takes what its script made with it. Undo brings all of it back.
    Select("GameGrid");
    Key("DELETE");
    CHECK(Names().find("GameGrid") == std::string::npos);
    CHECK(registry.GetEntityCount() == everything - 1 - 66 - 24 - 10);
    Key("Z", InputMods::Control);
    CHECK(registry.GetEntityCount() == everything);
    Select("GameGrid");
    CHECK(Picture() == before);

    // The sun's own settings, then undo through all of it: the file is as it was, comments included.
    Select("SkyBackground");
    const glm::vec3 light = RenderSystem::GetSunDirection(*editor.GetCamera());
    Drag("sunPos.x", 0.5f, 0.8f);
    CHECK(RenderSystem::GetSunDirection(*editor.GetCamera()) != light);
    Click("saveScene");
    CHECK(Get<std::string>("data.scene.error").empty());
    const std::string saved = ReadFile(path);
    CHECK(YAML::Load(saved)["scene"]["objects"].size() == 5);
    CHECK(std::count(saved.begin(), saved.end(), '#') == std::count(original.begin(), original.end(), '#'));
    while (Get<bool>("data.scene.canUndo"))
    {
        Key("Z", InputMods::Control);
    }
    CHECK(RenderSystem::GetSunDirection(*editor.GetCamera()) == light);
    Click("saveScene");
    CHECK(ReadFile(path) == original);
}

TEST_CASE_FIXTURE(EditorWindow, "Pictures are picked by their shape, placed, chosen and set in the editor, with undo")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    std::string still = ReadFile("../res/scenes/tests/PicturesDemo.yaml");
    for (size_t at = 0; (at = still.find("fps: 8", at)) != std::string::npos;)
    {
        still.replace(at, 6, "fps: 0"); // Frames play in the scene view too. Standing still, its captures can be compared.
    }
    WriteFile(folder.Path() / "Still.yaml", still);
    OpenCopy(path, (folder.Path() / "Still.yaml").string());
    Registry &registry = Registry::GetInstance();
    const auto selected = [&]() { return Get<std::string>("data.selectedEntityName"); };
    /// Where a point of an object's picture is in the window. 0, 0 is the picture's bottom left and 1, 1 its top right.
    const auto spot = [&](const std::string &object, const glm::vec2 &part)
    {
        const Box view = Find("onViewportClick($event)");
        const Camera &camera = *editor.GetCamera();
        const auto quad = SpriteSystem::GetQuad(registry.GetEntityByName(object), camera);
        const glm::vec4 clip = camera.Projection *
                               glm::lookAt(camera.transform.Pos, camera.transform.Pos + camera.front, camera.up) *
                               glm::vec4(quad.corner + quad.right * part.x + quad.up * part.y, 1.0f);
        const glm::vec2 across = glm::vec2(clip.x, -clip.y) / clip.w * 0.5f + 0.5f;
        return (glm::vec2(view.x, view.y) + across * glm::vec2(view.width, view.height)) / window.GetPixelRatio();
    };
    const auto clickAt = [&](const glm::vec2 &place)
    {
        window.SendTestCursor(place);
        window.SendTestMouseButton(place, true);
        window.SendTestMouseButton(place, false);
        Settle();
    };

    // The empty corner of a picture's frame belongs to what shows through it.
    clickAt(spot("BeforeCrate", {0.5f, 0.45f}));
    CHECK(selected() == "BeforeCrate");
    clickAt(spot("Tower", {0.05f, 0.97f}));
    CHECK(selected() == "Floor");
    clickAt(spot("BehindBlock", {0.5f, 0.1f}));
    CHECK_MESSAGE(selected() == "Block", "what covers a picture is what a click reaches");

    // Its settings are there at once, and one drag is one undo step.
    Select("Tower");
    REQUIRE(Get<std::string>("data.scene.assignmentMode") == "settings");
    REQUIRE(Setting("picture/pixelsPerUnit") == "64");
    const std::string before = Picture();
    Drag("picture/pixelsPerUnit", 0.23f, 0.6f);
    CHECK(std::stoi(Setting("picture/pixelsPerUnit")) > 100);
    CHECK(Picture() != before);
    Key("Z", InputMods::Control);
    CHECK_MESSAGE(Setting("picture/pixelsPerUnit") == "64", "one drag must be one step");
    CHECK(Picture() == before);
    CHECK_FALSE(Get<bool>("data.scene.dirty"));

    // Its shadow lies beside it and belongs to nobody: a click there reaches the floor.
    Drag("picture/shadow", 0.35f, 0.0f);
    CHECK(Setting("picture/shadow") == "0.00");
    CHECK(Picture() != before);
    Key("Z", InputMods::Control);
    CHECK(Picture() == before);
    clickAt(spot("Tower", {1.4f, 0.25f}));
    CHECK(selected() == "Floor");
    Select("Tower");

    // Dragging the picture moves its object.
    const double x = std::stod(Get<std::string>("data.inspector.posX"));
    const glm::vec2 wall = spot("Tower", {0.2f, 0.6f});
    DragMouse(wall, wall + glm::vec2(40.0f, 0.0f), MouseButtons::Left);
    CHECK(std::stod(Get<std::string>("data.inspector.posX")) > x + 0.1);
    Key("Z", InputMods::Control);

    // Another file, found by a part of its name.
    Click("setAssignmentMode('picture')");
    REQUIRE(Has("choosePicture(\"textures/placeholders/crate.png\")"));
    Click("focusInput('data.scene.picture')");
    Key("A", InputMods::Control);
    Type("figure");
    CHECK_FALSE(Has("choosePicture(\"textures/placeholders/crate.png\")"));
    Click("choosePicture(\"textures/placeholders/figure.png\")");
    CHECK(Setting("picture/picture") == "textures/placeholders/figure.png");
    CHECK(Get<std::string>("data.scene.error").empty());
    CHECK(Picture() != before);

    // The sheet holds 4 by 3 figures. Cutting it into 5 isn't possible, and says why.
    Click("showControlGroup(\"Frames\")");
    const auto type = [&](const std::string &key, const std::string &value)
    {
        Click("editControl(\"" + key + "\")");
        Key("A", InputMods::Control);
        Type(value);
        Key("ENTER");
    };
    type("picture/columns", "5");
    CHECK(Get<std::string>("data.controls.error") == doctest::Contains("192 x 216"));
    CHECK(Setting("picture/columns") == "1");
    type("picture/columns", "4");
    CHECK(Get<std::string>("data.controls.error").empty());
    type("picture/rows", "3");
    type("picture/frame", "8");
    CHECK(Setting("picture/frame") == "8");
    type("picture/rows", "1");
    CHECK_MESSAGE(Setting("picture/frame") == "3", "a frame that is gone can't play");
    Key("Z", InputMods::Control);
    CHECK_MESSAGE(Setting("picture/frame") == "8", "one change must be one step");
    Click("saveScene");
    CHECK(ReadFile(path) == doctest::Contains("frame: 8"));

    // An object without anything to show gets a picture.
    State()->SetValue("data.scene.objectName", std::string("Sign"));
    Click("addSceneObject");
    REQUIRE(selected() == "Sign");
    Click("setAssignmentMode('picture')");
    Click("choosePicture(\"textures/placeholders/crate.png\")");
    CHECK(registry.HasComponent<Sprite>(registry.GetEntityByName("Sign")));
    CHECK(Setting("picture/columns") == "1");
}

TEST_CASE_FIXTURE(EditorWindow, "A preview that can't run says so on its object")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    std::string scene = ReadFile("../res/games/vaporqube/scenes/Scene.yaml");
    const std::string lamp = "- name: \"light\"";
    REQUIRE(scene.find(lamp) != std::string::npos);
    WriteFile(path, scene.replace(scene.find(lamp), lamp.size(), "- name: \"lamp\""));
    State()->SetValue("data.scene.path", path.string());
    Click("openScene");
    Select("GameGrid");
    CHECK(Get<std::string>("data.controls.error") == doctest::Contains("needs an object for its light"));
    CHECK(ReactiveUI::GetInstance().GetRenderedHTML() == doctest::Contains("needs an object for its light"));
    Picture();
}

TEST_CASE_FIXTURE(EditorWindow, "Screen effects are added, tuned, reordered and switched off in the editor, with undo")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    std::filesystem::copy_file("../res/scenes/EditorTest.yaml", path);
    State()->SetValue("data.scene.path", path.string());
    Click("openScene");
    const std::string plain = Picture();

    Click("toggleMenu(\"tools\")");
    Click("runMenuItem(\"effects\")");
    REQUIRE(Get<std::string>("data.inspectorTab") == "effects");
    Click("showEffectChoices('effect')");
    Click("addEffect(\"Lens\")");
    CHECK_MESSAGE(!Has("addEffect(\"Lens\")"), "adding an effect must make room for its settings");
    CHECK(Setting("curve") == "0.15");
    const std::string bent = Picture();
    CHECK(bent != plain);

    Drag("curve", 0.3f, 0.8f);
    CHECK(std::stod(Setting("curve")) == doctest::Approx(0.3).epsilon(0.03));
    const std::string curve = Setting("curve");
    CHECK(Picture() != bent);
    Key("Z", InputMods::Control);
    CHECK_MESSAGE(Setting("curve") == "0.15", "one drag must be one step");
    CHECK(Picture() == bent);
    Key("Y", InputMods::Control);
    CHECK(Setting("curve") == curve);
    CHECK_MESSAGE(Get<std::string>("data.inspectorTab") == "effects", "undo must not leave the effects");

    Click("showEffectChoices('effect')");
    Click("addEffect(\"Bloom\")");
    CHECK(Get<int>("data.effects.selected") == 1);
    CHECK(Setting("strength") == "1.00");
    Click("moveEffect(-1)");
    CHECK(Get<int>("data.effects.selected") == 0);
    CHECK_MESSAGE(Setting("strength") == "1.00", "the moved effect must stay selected");
    Click("toggleEffect(1)");
    CHECK_MESSAGE(Get<int>("data.effects.selected") == 0, "switching an effect must not select it");
    Click("saveScene");
    CHECK(ReadFile(path) == doctest::Contains("effects:\n  - effect: Bloom\n  - effect: Lens\n    curve: " +
                                              curve + "\n    enabled: false"));

    Click("removeEffect");
    CHECK_MESSAGE(Setting("curve") == curve, "the next effect moves up and is selected");
    Click("removeEffect");
    CHECK(Setting("curve").empty());
    CHECK(Picture() == plain);

    // Clicking an object shows the object.
    Click(SelectFirstObject());
    CHECK(Get<std::string>("data.inspectorTab") == "object");
    CHECK(Has("assignSceneMesh"));
}

TEST_CASE_FIXTURE(EditorWindow, "Presets can be tried one after the other, combined, tuned and undone")
{
    State()->SetValue("data.scene.path", std::string("../res/scenes/EditorTest.yaml"));
    Click("openScene");
    const std::string plain = Picture();
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('preset')");
    Click("usePreset(\"RetroPixels\")");
    CHECK(Get<sol::table>("data.effects.list").size() == 1);
    const std::string pixels = Picture();
    CHECK(pixels != plain);
    Click("usePreset(\"NeonGlow\")");
    CHECK_MESSAGE(Get<sol::table>("data.effects.list").size() == 1, "Use must replace the list");
    Click("addPreset(\"RetroPixels\")");
    CHECK(Get<sol::table>("data.effects.list").size() == 2);
    CHECK_MESSAGE(Get<int>("data.effects.selected") == 1, "the first effect of the added preset must be selected");
    CHECK_FALSE(Has("grabControl(\"shades\")", "mousedown"));
    Click("selectEffect(1)");
    CHECK_MESSAGE(!Has("usePreset(\"NeonGlow\")"), "a click on an effect must show its settings instead of the presets");
    CHECK(Setting("shades") == "6");
    Drag("rows", 0.3f, 0.1f);
    CHECK(std::stoi(Setting("rows")) < 100);

    for (int step = 0; step < 3; ++step) // the drag, the added preset, the second preset
    {
        Key("Z", InputMods::Control);
    }
    CHECK(Picture() == pixels);
    Key("Z", InputMods::Control);
    CHECK(Picture() == plain);
}

namespace
{
    /// An effect of the test's own among the engine's effects, for as long as the test runs
    struct TestEffect
    {
        const std::filesystem::path path = "../res/shaders/effects/WindowTest.shader";
        const std::string text = "// WindowTest: for EditorWindowTests.cpp.\n#shader vertex\n#version 330 core\n"
                                 "#include \"../include/FullScreen.glsl\"\n#shader fragment\n#version 330 core\n"
                                 "in vec2 uv;\nout vec4 FragColor;\nuniform sampler2D picture;\n"
                                 "void main()\n{\n    vec3 color = texture(picture, uv).rgb;\n"
                                 "    FragColor = vec4(color, 1.0);\n}\n";

        TestEffect() { WriteFile(path, text); }
        ~TestEffect()
        {
            std::filesystem::remove(path);
            std::error_code error;
            std::filesystem::remove("code-editor.sh", error);
            std::filesystem::remove("code-editor.txt", error);
        }
    };
}

TEST_SUITE_BEGIN("shader panel");

TEST_CASE_FIXTURE(EditorWindow, "The code of an effect is typed next to its picture, which follows, at 1x and 2x")
{
    const TestEffect effect;
    float ratio = 1.0f;
    SUBCASE("1x") { ratio = 1.0f; }
    SUBCASE("2x") { ratio = 2.0f; }
    window.SetSimulatedPixelRatio(ratio);
    State()->SetValue("data.layout.codeHeight", 560);
    State()->SetValue("data.scene.path", std::string("../res/scenes/EditorTest.yaml"));
    Click("openScene");
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('effect')");
    Click("addEffect(\"WindowTest\")");
    const std::string plain = Picture();
    const Box whole = Find("onViewportClick($event)");
    Click("toggleCode");
    CHECK(Find("onViewportClick($event)").height < whole.height);
    CHECK_MESSAGE(Get<sol::table>("data.code.notes")[1]["word"].get<std::string>() == "main", "it opens where the work is done");
    const std::string half = Picture();

    // A line that isn't finished keeps the picture, and says what is wrong where it is.
    ClickCode("rgb");
    Key("ENTER");
    Type("color = color.bgr * TYPED");
    REQUIRE(Await([&] { return Get<sol::table>("data.code.mistakes").size() > 0; }));
    const int line = Get<sol::table>("data.code.mistakes")[1]["line"];
    CHECK_MESSAGE((line == 13 || line == 14), "drivers notice a missing ; on the next line, too: ", line);
    Click("goToCodeLine(" + std::to_string(line) + ")");
    CHECK(Get<int>("data.code.line") == line);
    CHECK(Get<std::string>("data.code.html") == doctest::Contains("code-wrong"));
    CHECK(Picture() == half);

    ClickCode("TYPED");
    for (int i = 0; i < 5; ++i) Key("BACKSPACE");
    Type("0.5;");
    REQUIRE(Await([&] { return Get<sol::table>("data.code.mistakes").size() == 0; }));
    CHECK(Picture() != half);
    CHECK(Get<bool>("data.code.unsaved"));
    CHECK(ReadFile(effect.path) == effect.text);

    // A new setting gets its slider while it is typed.
    ClickCode("sampler2D");
    Key("ENTER");
    Type("uniform float light = 1.0; // { label = \"Light\", min = 0, max = 2 }");
    CHECK(Await([&] { return Setting("light") == "1.00"; }));

    // Take it all back, with the keys and with the button.
    for (int i = 0; i < 40 && Get<bool>("data.code.unsaved"); ++i) Key("Z", InputMods::Super);
    CHECK(Await([&] { return Setting("light").empty(); }));
    CHECK(Picture() == half);
    Type("TYPED");
    CHECK(Get<bool>("data.code.unsaved"));
    Click("discardCode");
    CHECK_FALSE(Get<bool>("data.code.unsaved"));

    Click("toggleCode");
    CHECK(Picture() == plain);
    CHECK_MESSAGE(Get<std::string>("data.focusedField").empty(), "hidden code must not get keys");
}

TEST_CASE_FIXTURE(EditorWindow, "Keys in the code stay there, and the mouse selects and copies, at 1x and 2x")
{
    float ratio = 1.0f;
    SUBCASE("1x") { ratio = 1.0f; }
    SUBCASE("2x") { ratio = 2.0f; }
    window.SetSimulatedPixelRatio(ratio);
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    OpenCopy(path, "../res/scenes/EditorTest.yaml");
    const std::string names = Names();
    Click(SelectFirstObject());
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('effect')");
    Click("addEffect(\"Lens\")");
    if (!Get<bool>("data.code.open"))
    {
        Click("toggleMenu(\"tools\")");
        Click("runMenuItem(\"code\")");
    }
    REQUIRE(Get<bool>("data.code.open"));

    const int row = ClickCode(">main<");
    DragCode(row, 0, row, 4);
    Key("C", InputMods::Super);
    CHECK(window.GetClipboardText() == "void");
    Key("DELETE");
    CHECK_MESSAGE(Names() == names, "Delete must not reach the selected object");
    CHECK(Get<bool>("data.code.unsaved"));
    const bool scene = Get<bool>("data.scene.canUndo");
    Key("Z", InputMods::Super);
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
    CHECK(Get<bool>("data.scene.canUndo") == scene);

    const std::string before = Get<std::string>("data.code.html");
    ScrollCode(-3.0f);
    CHECK_MESSAGE(Get<std::string>("data.code.html") != before, "the wheel scrolls the code");

    // The scene view gets the keys back when it is clicked.
    const glm::vec2 view = Center(Find("onViewportClick($event)"));
    DragMouse(view, view, 1);
    CHECK(Get<std::string>("data.focusedField").empty());
    Click("saveScene");
}

TEST_CASE_FIXTURE(EditorWindow, "Code is saved by its own shortcut, and the editor asks before it is lost")
{
    const TestEffect effect;
    State()->SetValue("data.scene.path", std::string("../res/scenes/EditorTest.yaml"));
    Click("openScene");
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('effect')");
    Click("addEffect(\"WindowTest\")");
    Click("toggleCode");
    ClickCode("rgb");
    Type(" // one");
    Key("S", InputMods::Super);
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
    CHECK(ReadFile(effect.path) == doctest::Contains("rgb; // one\n"));
    CHECK_MESSAGE(Get<bool>("data.scene.dirty"), "the scene is another file");

    Type(" two");
    Key("Q", InputMods::Super);
    REQUIRE(open);
    CHECK(Get<bool>("data.quitDialog"));
    CHECK(Get<std::string>("data.code.allUnsaved") == "WindowTest.shader");
    Click("cancelQuit");

    // Another effect keeps the first one's changes.
    Click("showEffectChoices('effect')");
    Click("addEffect(\"Color\")");
    CHECK(Get<std::string>("data.code.file") == "Color.shader");
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
    Click("selectEffect(0)");
    CHECK(Get<bool>("data.code.unsaved"));
}

TEST_CASE_FIXTURE(EditorWindow, "What another program saves shows at once, but not over what is typed here")
{
    const TestEffect effect;
    State()->SetValue("data.layout.codeHeight", 560);
    State()->SetValue("data.scene.path", std::string("../res/scenes/EditorTest.yaml"));
    Click("openScene");
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('effect')");
    Click("addEffect(\"WindowTest\")");
    const std::string before = Picture();
    const auto darker = [&](const std::string &by)
    {
        std::string text = effect.text;
        return text.replace(text.find("vec4(color,"), 11, "vec4(color * " + by + ",");
    };
    REQUIRE(Await([start = std::chrono::steady_clock::now()] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(600); }));

    // Also while the panel is closed
    WriteFile(effect.path, darker("0.25"));
    std::string after;
    CHECK(Await([&] { return (after = Picture()) != before; }));

    Click("toggleCode");
    CHECK(Get<std::string>("data.code.html") == doctest::Contains("0.25"));
    WriteFile(effect.path, darker("0.125"));
    CHECK(Await([&] { return Get<std::string>("data.code.html").find("0.125") != std::string::npos; }));
    CHECK_FALSE(Get<bool>("data.code.unsaved"));

    ClickCode("rgb");
    Type(" // mine");
    WriteFile(effect.path, darker("0.0625"));
    REQUIRE(Await([&] { return Get<bool>("data.code.outside"); }));
    CHECK(Get<std::string>("data.code.html") == doctest::Contains("// mine"));
    Click("takeCodeFile");
    CHECK(Get<std::string>("data.code.html") == doctest::Contains("0.0625"));
    CHECK_FALSE(Get<bool>("data.code.outside"));
    CHECK_FALSE(Get<bool>("data.code.unsaved"));

#ifndef _WIN32
    // The user's own code editor gets the file, saved.
    WriteFile("code-editor.sh", "#!/bin/sh\necho \"$1\" > code-editor.part\nmv code-editor.part code-editor.txt\n");
    std::filesystem::permissions("code-editor.sh", std::filesystem::perms::owner_all);
    setenv("IMHOTEP_CODE_EDITOR", "./code-editor.sh", 1);
    ClickCode("rgb");
    Type(" // saved first");
    Click("openCodeOutside");
    unsetenv("IMHOTEP_CODE_EDITOR");
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
    CHECK(ReadFile(effect.path) == doctest::Contains("// saved first"));
    REQUIRE(Await([] { return std::filesystem::exists("code-editor.txt"); }));
    CHECK(ReadFile("code-editor.txt") == doctest::Contains("res/shaders/effects/WindowTest.shader"));
    CHECK(Get<std::string>("data.code.message") == doctest::Contains("Opened with"));
#endif
}

TEST_CASE_FIXTURE(EditorWindow, "The picture can be seen after each effect")
{
    State()->SetValue("data.scene.path", std::string("../res/scenes/EditorTest.yaml"));
    Click("openScene");
    const std::string plain = Picture();
    Click("showInspectorTab('effects')");
    Click("showEffectChoices('effect')");
    Click("addEffect(\"Color\")");
    Drag("brightness", 0.3f, 0.8f);
    const std::string one = Picture();
    Click("showEffectChoices('effect')");
    Click("addEffect(\"Pixels\")");
    const std::string both = Picture();
    REQUIRE(both != one);

    Click("showEffectsUpTo(0)");
    CHECK(Picture() == plain);
    Click("showEffectsUpTo(1)");
    CHECK(Picture() == one);
    Click("showEffectsUpTo(2)");
    CHECK(Picture() == both);
    CHECK_MESSAGE(Get<int>("data.effects.upTo") == -1, "after the last one is all of them, also when more are added");

    Click("showEffectsUpTo(1)");
    Click("showInspectorTab('object')");
    CHECK_MESSAGE(Picture() == both, "elsewhere the view is the scene's");
    Click("showInspectorTab('effects')");
    CHECK(Picture() == one);
    Click("showEffectsUpTo(1)");
    CHECK_MESSAGE(Picture() == both, "a second click goes back");
}

TEST_CASE_FIXTURE(EditorWindow, "A game's own effect shows its own code, beside the engine's of the same name")
{
    namespace fs = std::filesystem;
    const TestEffect effect;
    const std::string engineText = ReadFile(effect.path);
    TemporaryDirectory folder("imhotep-editor-window");
    const fs::path game = fs::canonical(folder.Path()) / "game";
    fs::copy("../examples/game-folder", game, fs::copy_options::recursive);
    fs::create_directories(game / "shaders/effects");
    fs::create_directories(game / "shaders/include");
    const fs::path own = game / "shaders/effects/WindowTest.shader";
    const auto include = [&](const std::string &color)
    { WriteFile(game / "shaders/include/Own.glsl", "vec4 Own() { return vec4(" + color + ", 1.0); }\n"); };
    include("1.0, 0.0, 0.0");
    WriteFile(own, "#shader vertex\n#version 330 core\n#include \"../include/FullScreen.glsl\"\n#shader fragment\n#version 330 core\n"
                   "#include \"../include/Own.glsl\"\nuniform sampler2D picture;\nin vec2 uv;\nout vec4 FragColor;\n"
                   "void main()\n{\n    FragColor = Own();\n}\n");
    const auto open = [&](const fs::path &path)
    {
        State()->SetValue("data.scene.path", path.string());
        Click(Get<bool>("data.scene.dirty") ? "discardAndOpenScene" : "openScene");
        REQUIRE(Get<std::string>("data.scene.error") == "");
        Click("showInspectorTab('effects')");
        Click("showEffectChoices('effect')");
        Click("addEffect(\"WindowTest\")");
    };

    open("../res/scenes/EditorTest.yaml");
    Click("toggleCode");
    ClickCode("rgb");
    Type(" // engine");
    CHECK(Get<bool>("data.code.unsaved"));

    // The game's file, not what is typed in the engine's.
    open(game);
    CHECK(Get<std::string>("data.code.html") == doctest::Contains("Own"));
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
    CHECK(Get<std::string>("data.controls.error") == "");
    const std::string red = Picture();

    // A file that it includes is watched in the game's folder too.
    REQUIRE(Await([start = std::chrono::steady_clock::now()] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(600); }));
    include("0.0, 1.0, 0.00");
    CHECK(Await([&] { return Picture() != red; }));

    ClickCode("FragColor = ");
    Type(" // game");
    Key("S", InputMods::Super);
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
    CHECK(ReadFile(own) == doctest::Contains("Own(); // game\n"));
    CHECK(ReadFile(effect.path) == engineText);

    // Back in the engine's scene, its own unsaved text is still there.
    open("../res/scenes/EditorTest.yaml");
    CHECK(Get<bool>("data.code.unsaved"));
    CHECK(Get<std::string>("data.code.html") == doctest::Contains("engine"));
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("UI pages");

namespace
{
    /// A small game with a menu, in the build folder, and the editor's UI view open on it
    struct UIView : EditorWindow
    {
        const std::filesystem::path folder = "ui-view-test";
        const std::string html = "<html>\n<head></head>\n<body>\n  <div v-if=\"data.open\" class=\"menu\">{{ data.title }}</div>\n"
                                 "  <div v-if=\"not data.open\" class=\"play\">ipsum</div>\n</body>\n</html>\n";
        const std::string css = ".menu {\n    background: #ff0000;\n    height: 200px;\n}\n.play {\n    background: #00ff00;\n    height: 100px;\n}\n";
        const std::string lua = "return { data = { open = true, title = \"lorem\" }, methods = {} }\n";

        UIView()
        {
            std::filesystem::remove_all(folder);
            for (const char *kind : {"templates", "styles", "state"}) std::filesystem::create_directories(folder / kind);
            WriteFile(Path("html"), html);
            WriteFile(Path("css"), css);
            WriteFile(Path("lua"), lua);
            SetScene("Other.yaml");
        }
        ~UIView() { std::filesystem::remove_all(folder); }

        /// The scene that the game starts with
        void SetScene(const std::string &scene)
        {
            WriteFile(folder / "settings.yaml", "game:\n  scenePath: scenes/" + scene + "\n  htmlPath: ../build/ui-view-test/templates/menu.html\n"
                                                "  cssPath: ../build/ui-view-test/styles/menu.css\n  luaStatePath: ../build/ui-view-test/state/menu.lua\n"
                                                "window:\n  windowWidth: 1000\n  windowHeight: 500\n");
        }

        std::filesystem::path Path(const std::string &kind) const
        {
            return folder / (kind == "html" ? "templates" : kind == "css" ? "styles" : "state") / ("menu." + kind);
        }

        void OpenView()
        {
            State()->SetValue("data.play.configPath", std::string("../build/ui-view-test/settings.yaml"));
            Click("toggleMenu(\"view\")");
            Click("runMenuItem(\"viewUI\")");
        }

        void ShowTab(const std::string &label)
        {
            for (const auto &[index, tab] : Get<sol::table>("data.code.tabs"))
            {
                if (tab.as<sol::table>()["label"].get<std::string>() == label)
                {
                    Click("showCodeTab(\"" + tab.as<sol::table>()["path"].get<std::string>() + "\")");
                    return;
                }
            }
            FAIL("no tab named ", label);
        }

        /// Color of the page at a place on it, from 0 to 1 across and down, once it is @p wanted or has had time to be
        std::string ColorAt(float across, float down, const std::string &wanted)
        {
            std::string color;
            Await([&]
            {
                std::string png, error;
                REQUIRE_MESSAGE(editor.CaptureFramePNG(true, png, error), error);
                int width = 0, height = 0, channels = 0;
                stbi_set_flip_vertically_on_load(0);
                auto *pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc *>(png.data()), static_cast<int>(png.size()),
                                                     &width, &height, &channels, 3);
                stbi_set_flip_vertically_on_load(1); // As the engine sets it for textures
                REQUIRE(pixels);
                CHECK_MESSAGE(static_cast<float>(width) / height == doctest::Approx(2.0f).epsilon(0.02), "the shape of the game's window");
                const auto *pixel = pixels + 3 * (static_cast<int>(down * height) * width + static_cast<int>(across * width));
                char text[8];
                std::snprintf(text, sizeof(text), "#%02x%02x%02x", pixel[0], pixel[1], pixel[2]);
                color = text;
                stbi_image_free(pixels);
                return color == wanted;
            });
            return color;
        }

        std::string Shown() const
        {
            std::string names;
            for (const auto &[index, screen] : Get<sol::table>("data.ui.screens"))
            {
                names += screen.as<sol::table>()["shown"].get<bool>() ? screen.as<sol::table>()["name"].get<std::string>() + " " : "";
            }
            return names;
        }
    };
}

TEST_CASE_FIXTURE(UIView, "A game's page is typed next to its picture, which follows, at 1x and 2x")
{
    SUBCASE("1x") { window.SetSimulatedPixelRatio(1.0f); }
    SUBCASE("2x") { window.SetSimulatedPixelRatio(2.0f); }
    Settle();
    OpenView();
    CHECK(Get<std::string>("data.code.file") == "menu.html");
    // On a Retina display the game's window has twice the pixels, and its page takes each for one of its own.
    const float below = window.GetPixelRatio() > 1.5f ? 0.3f : 0.6f;
    const std::string empty = "#141417";
    CHECK(ColorAt(0.9f, 0.1f, "#ff0000") == "#ff0000");
    CHECK(ColorAt(0.9f, below, empty) == empty);

    ShowTab("CSS");
    ClickCode("200px");
    for (int i = 0; i < 6; ++i) Key("BACKSPACE");
    Type("400px;");
    CHECK(ColorAt(0.9f, below, "#ff0000") == "#ff0000");
    CHECK(Get<bool>("data.code.unsaved"));
    CHECK_MESSAGE(ReadFile(Path("css")) == css, "typing changes no file");
    for (int i = 0; i < 20 && Get<bool>("data.code.unsaved"); ++i) Key("Z", InputMods::Super);
    CHECK(ColorAt(0.9f, below, empty) == empty);
}

TEST_CASE_FIXTURE(UIView, "On a Retina display, a page has the size that its game gives it")
{
    window.SetSimulatedPixelRatio(2.0f);
    Settle();
    OpenView();
    CHECK_FALSE(Get<bool>("data.ui.normalSize"));
    CHECK(ColorAt(0.9f, 0.3f, "#141417") == "#141417");
    Click("setPageSize(true)");
    CHECK(ColorAt(0.9f, 0.3f, "#ff0000") == "#ff0000");

    WriteFile(Path("lua"), "-- GameManager.htmlRenderer:SetPixelRatio(2)\n" + lua);
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewScene\")");
    OpenView();
    CHECK(Get<bool>("data.ui.normalSize"));
}

TEST_CASE_FIXTURE(UIView, "A page keeps its own style, and the editor keeps its own")
{
    const Box menu = Find("toggleMenu(\"file\")"); // Both have a class named menu.
    OpenView();
    CHECK(ColorAt(0.9f, 0.1f, "#ff0000") == "#ff0000");
    CHECK(Find("toggleMenu(\"file\")").height == menu.height);
}

TEST_CASE_FIXTURE(UIView, "The picture stays while the code is unfinished, and the mistake shows at its line")
{
    OpenView();
    ClickCode("ipsum");
    Key("ENTER");
    Type("<b class=\"x\"");
    REQUIRE(Await([&] { return Get<sol::table>("data.code.mistakes").size() > 0; }));
    CHECK(Get<sol::table>("data.code.mistakes")[1]["line"].get<int>() == 6);
    CHECK(ColorAt(0.9f, 0.1f, "#ff0000") == "#ff0000");
    ShowTab("CSS");
    CHECK_MESSAGE(Get<sol::table>("data.code.tabs")[1]["wrong"].get<bool>(), "the other tab still says so");
    ShowTab("HTML");
    ClickCode("class");
    Type("></b>");
    CHECK(Await([&] { return Get<sol::table>("data.code.mistakes").size() == 0; }));
}

TEST_CASE_FIXTURE(UIView, "Another screen shows with a click, which also goes to its code")
{
    OpenView();
    REQUIRE(Shown() == "menu ");
    Click("showScreen(1)");
    CHECK(Shown() == "play ");
    CHECK(Get<int>("data.code.line") == 5);
    CHECK(ColorAt(0.9f, 0.1f, "#00ff00") == "#00ff00");
    CHECK(Setting("open") == "false");

    // The same by its value, and back
    Click("resetControl(\"open\")");
    CHECK(Shown() == "menu ");
    Click("showControlGroup(\"Values\")");
    Click("editControl(\"title\")");
    Type(" dolor");
    Key("ENTER");
    CHECK(Setting("title") == "lorem dolor");
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
}

TEST_CASE_FIXTURE(UIView, "Save writes all files of the page, and the editor asks before unsaved ones are lost")
{
    OpenView();
    ClickCode("ipsum");
    Type("<!-- one -->");
    ShowTab("CSS");
    ClickCode("200px");
    Type(" /* two */");
    Key("Q", InputMods::Super);
    REQUIRE(open);
    CHECK(Get<std::string>("data.code.allUnsaved") == "menu.css, menu.html");
    Click("cancelQuit");

    Click("toggleMenu(\"file\")");
    Click("runMenuItem(\"save\")");
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
    CHECK(ReadFile(Path("html")) == doctest::Contains("ipsum</div><!-- one -->\n"));
    CHECK(ReadFile(Path("css")) == doctest::Contains("200px; /* two */\n"));
    CHECK(ReadFile(Path("lua")) == lua);

    // Undo in the menu is for the code here, and never for the scene behind it.
    CHECK(Get<bool>("data.edit.canUndo"));
    Click("toggleMenu(\"edit\")");
    Click("runMenuItem(\"undo\")");
    CHECK(Get<bool>("data.code.unsaved"));
    CHECK_FALSE(Get<bool>("data.scene.dirty"));
    Key("Y", InputMods::Super);
    CHECK_FALSE(Get<bool>("data.code.unsaved"));
}

TEST_CASE_FIXTURE(UIView, "What another program saves in a page shows at once")
{
    OpenView();
    CHECK(ColorAt(0.9f, 0.1f, "#ff0000") == "#ff0000");
    REQUIRE(Await([start = std::chrono::steady_clock::now()] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(600); }));
    std::string blue = css;
    WriteFile(Path("css"), blue.replace(blue.find("#ff0000"), 7, "#0000ff"));
    CHECK(ColorAt(0.9f, 0.1f, "#0000ff") == "#0000ff");
}

TEST_CASE_FIXTURE(UIView, "A new page can be made, and a game without pages says so")
{
    OpenView();
    Click("createPage");
    CHECK_FALSE(Get<std::string>("data.ui.error").empty());
    Click("focusInput('data.ui.newName')");
    Type("bag");
    Click("createPage");
    CHECK(Get<std::string>("data.ui.error").empty());
    CHECK(Get<sol::table>("data.ui.pages").size() == 2);
    CHECK(Get<std::string>("data.code.file") == "bag.html");
    CHECK(Get<sol::table>("data.code.mistakes").size() == 0);
    CHECK(ColorAt(0.9f, 0.9f, "#1e1e1e") == "#1e1e1e");
    Click("openPage(\"menu\")");
    CHECK(ColorAt(0.9f, 0.1f, "#ff0000") == "#ff0000");

    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewScene\")");
    CHECK_FALSE(Get<bool>("data.code.shown"));
    CHECK(Has("saveScene"));
    State()->SetValue("data.play.configPath", std::string("missing.yaml"));
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewUI\")");
    CHECK(Get<std::string>("data.ui.error") == doctest::Contains("missing.yaml"));
    CHECK_FALSE(Get<bool>("data.code.shown"));
}

namespace
{
    /// The UI view with a page whose places are easy to work out: 1 CSS pixel is half a window unit or more
    struct UIElement : UIView
    {
        const std::string boxes = "<html>\n<head></head>\n<body>\n  <div class=\"menu\">\n    <div class=\"go\">lorem</div>\n"
                                  "    <div v-for=\"n in data.list\" class=\"row\">{{ n }}</div>\n  </div>\n  <p>ipsum</p>\n</body>\n</html>\n";
        const std::string look = "body {\n    margin: 0;\n}\n.menu {\n    display: flex;\n    flex-direction: column;\n    align-items: center;\n"
                                 "    width: 1000px;\n}\n.go {\n    padding: 40px 100px;\n    background: #ff0000;\n}\n.row {\n    width: 200px;\n"
                                 "    height: 50px;\n    margin: 20px;\n    background: #00ff00;\n}\n";

        void OpenBoxes()
        {
            WriteFile(Path("html"), boxes);
            WriteFile(Path("css"), look);
            WriteFile(Path("lua"), "return { data = { list = { 1, 2 } }, methods = {} }\n");
            OpenView();
            Settle();
        }

        /// A place on the page, in the window. The picture has the shape of the game's window, in the middle of its room.
        glm::vec2 OnPage(float x, float y) const
        {
            const Box room = Find("onViewportClick($event)");
            const float scale = GetScale();
            const float ratio = window.GetPixelRatio();
            const glm::vec2 corner = glm::vec2(room.x + room.width / 2.0f, room.y + room.height / 2.0f) / ratio - glm::vec2(500.0f, 250.0f) * scale;
            return corner + glm::vec2(x, y) * scale;
        }
        float GetScale() const
        {
            const Box room = Find("onViewportClick($event)");
            return std::min(room.width / 1000.0f, room.height / 500.0f) / window.GetPixelRatio();
        }

        void ClickPage(float x, float y)
        {
            window.SendTestCursor(OnPage(x, y));
            window.SendTestMouseButton(OnPage(x, y), true);
            window.SendTestMouseButton(OnPage(x, y), false);
            Settle();
        }

        /// Drags by CSS pixels, slowly enough for the page to be drawn on the way
        void DragPage(const glm::vec2 &from, const glm::vec2 &by, int mods = 0)
        {
            window.SendTestCursor(OnPage(from.x, from.y));
            window.SendTestMouseButton(OnPage(from.x, from.y), true, 0, mods);
            for (int step = 1; step <= 5; ++step)
            {
                const glm::vec2 at = from + by * (step / 5.0f);
                window.SendTestCursor(OnPage(at.x, at.y));
                WaitForPage();
            }
            window.SendTestMouseButton(OnPage(from.x + by.x, from.y + by.y), false);
            WaitForPage();
        }
        void WaitForPage()
        {
            for (int frame = 0; frame < 4; ++frame)
            {
                Settle();
                std::this_thread::sleep_for(std::chrono::milliseconds(15)); // The page has a thread of its own.
            }
        }

        /// The selected element's path, as in `body div.menu`
        std::string Selected() const
        {
            std::string names;
            for (const auto &[index, part] : Get<sol::table>("data.ui.element.path"))
            {
                names += (names.empty() ? "" : " ") + part.as<sol::table>()["name"].get<std::string>();
            }
            return Get<bool>("data.ui.element.shown") ? names : "";
        }

        /// Everything typed or dragged, saved
        std::string Saved(const std::string &kind)
        {
            Key("S", InputMods::Control);
            return ReadFile(Path(kind));
        }
        std::string Look(const std::string &from, const std::string &to) const
        {
            std::string changed = look;
            return changed.replace(changed.find(from), from.size(), to);
        }
    };
}

TEST_CASE_FIXTURE(UIElement, "A click in a page's picture selects what is there and goes to its code")
{
    OpenBoxes();
    window.SendTestCursor(OnPage(500.0f, 60.0f));
    Settle();
    CHECK(Get<std::string>("data.ui.tag.text").find("div.go") == 0);
    CHECK_MESSAGE(Selected().empty(), "only a click selects");
    ClickPage(500.0f, 60.0f);
    CHECK(Selected() == "body div.menu div.go");
    CHECK(Get<int>("data.ui.element.htmlLine") == 5);
    CHECK(Get<int>("data.ui.element.cssLine") == 10);
    CHECK(Get<int>("data.code.line") == 5);
    ShowTab("CSS");
    CHECK_MESSAGE(Get<int>("data.code.line") == 10, "the other file is at its code too");

    // One line of the template makes both rows.
    ClickPage(500.0f, 215.0f);
    CHECK(Selected() == "body div.menu div.row");
    CHECK(Get<int>("data.ui.element.htmlLine") == 6);
    CHECK(Get<std::string>("data.ui.element.note").find("2 of these") != std::string::npos);
    Click("pickElement(1)");
    CHECK(Selected() == "body div.menu");

    Key("ESCAPE");
    CHECK(Selected().empty());
    CHECK(open);
    CHECK_MESSAGE(Saved("css") == look, "looking changes nothing");
}

TEST_CASE_FIXTURE(UIElement, "Dragging the edge of an element writes its CSS, as one step of undo, at 1x and 2x")
{
    SUBCASE("1x") { window.SetSimulatedPixelRatio(1.0f); }
    SUBCASE("2x") { window.SetSimulatedPixelRatio(2.0f); }
    Settle();
    const bool retina = window.GetPixelRatio() > 1.5f;
    OpenBoxes();
    if (retina)
    {
        Click("setPageSize(true)");
        WaitForPage();
    }

    // The first row is 200 wide in the middle, so its right edge is at 600. Both edges move, so 30 more there is 60 more.
    const float row = 80.0f + 19.0f + 20.0f + 25.0f; // About its middle
    ClickPage(500.0f, row);
    REQUIRE(Selected() == "body div.menu div.row");
    DragPage({600.0f, row}, {30.0f, 0.0f});
    CHECK(Get<std::string>("data.code.file") == "menu.css");
    const std::string wide = Setting("width");
    CHECK_MESSAGE(std::abs(std::stoi(wide) - 260) <= 4, "the edge follows the mouse: ", wide);
    CHECK(Get<std::string>("data.controls.error").empty());
    Key("Z", InputMods::Control);
    CHECK_MESSAGE(Saved("css") == look, "one undo takes the whole drag back");
    Key("Y", InputMods::Control);
    CHECK(Saved("css") == Look("width: 200px", "width: " + wide + "px"));
}

TEST_CASE_FIXTURE(UIElement, "Padding, margin and the element itself can be dragged, and sliders and Esc work too")
{
    OpenBoxes();
    ClickPage(500.0f, 30.0f);
    REQUIRE(Selected() == "body div.menu div.go");
    // What is as large as its words grows by its padding.
    const float down = 80.0f + 19.0f;
    const auto bottom = [&] { return glm::vec2(500.0f, std::stof(Get<std::string>("data.ui.tag.text").substr(Get<std::string>("data.ui.tag.text").rfind(' ')))); };
    window.SendTestCursor(OnPage(500.0f, 30.0f));
    Settle();
    const glm::vec2 edge = bottom();
    CHECK(edge.y == doctest::Approx(down).epsilon(0.1));
    DragPage(edge, {0.0f, 20.0f});
    CHECK(std::abs(std::stoi(Get<std::string>("data.controls.group") == "Padding" ? Setting("padding-top") : Setting("padding-top")) - 50) <= 1);
    CHECK_MESSAGE(Setting("padding-top") == Setting("padding-bottom"), "the words stay in the middle");
    CHECK(Setting("padding-left") == "100");
    Key("Z", InputMods::Control);
    CHECK(Setting("padding-top") == "40");

    // Esc puts back what is held.
    window.SendTestCursor(OnPage(edge.x, edge.y));
    window.SendTestMouseButton(OnPage(edge.x, edge.y), true);
    window.SendTestCursor(OnPage(edge.x, edge.y + 30.0f));
    WaitForPage();
    CHECK(Setting("padding-top") != "40");
    Key("ESCAPE");
    CHECK(Setting("padding-top") == "40");
    window.SendTestMouseButton(OnPage(edge.x, edge.y + 30.0f), false);
    CHECK(Selected() == "body div.menu div.go");

    // The element itself, down: it stands first in its menu, so its margin moves it.
    DragPage({480.0f, 30.0f}, {0.0f, 24.0f});
    CHECK(std::abs(std::stoi(Setting("margin-top")) - 24) <= 1);
    Key("Z", InputMods::Control);

    Click("showControlGroup(\"Padding\")");
    Drag("padding-left", 0.5f, 0.75f);
    CHECK(Setting("padding-left") == "150");
    CHECK(Saved("css") == Look("padding: 40px 100px", "padding: 40px 100px 40px 150px"));
    Key("Z", InputMods::Control);
    CHECK_MESSAGE(Saved("css") == look, "a slider's drag is one step too");
}

TEST_CASE_FIXTURE(UIElement, "Changes can go to one element alone, and undo goes back through both files in order")
{
    OpenBoxes();
    ClickPage(500.0f, 30.0f);
    Click("showControlGroup(\"Padding\")");
    Click("editControl(\"padding-top\")");
    for (int i = 0; i < 2; ++i) Key("BACKSPACE");
    Type("44");
    Key("ENTER");
    CHECK(Get<std::string>("data.code.file") == "menu.css");
    Click("setOnlyThis(true)");
    Click("editControl(\"padding-top\")");
    for (int i = 0; i < 2; ++i) Key("BACKSPACE");
    Type("48");
    Key("ENTER");
    CHECK(Get<std::string>("data.code.file") == "menu.html");
    const std::string html = Saved("html");
    CHECK(html.find("<div class=\"go\" style=\"padding-top: 48px\">lorem</div>") != std::string::npos);
    CHECK(ReadFile(Path("css")) == Look("padding: 40px 100px", "padding: 44px 100px 40px"));
    CHECK(Selected() == "body div.menu div.go");

    Key("Z", InputMods::Control);
    CHECK(Get<std::string>("data.code.file") == "menu.html");
    CHECK(Saved("html") == boxes);
    CHECK(ReadFile(Path("css")) != look);
    Key("Z", InputMods::Control);
    CHECK(Get<std::string>("data.code.file") == "menu.css");
    CHECK(Saved("css") == look);
}

TEST_CASE_FIXTURE(UIElement, "A number in the code is dragged with Ctrl held, and the picture follows")
{
    OpenBoxes();
    ClickPage(500.0f, 30.0f);
    ShowTab("CSS");
    const int line = ClickCode("40px");
    const Box code = Find("pressCode($event)", "mousedown");
    const float column = Find("measureCode").width / 50.0f;
    const float row = std::ceil(std::round(Get<float>("data.fontSize") * 0.75f) * 1.45f);
    const glm::vec2 at(code.x + (13.5f + 6.0f) * column, code.y + (line + 0.5f) * row);
    window.EnableTestInputOverrides(true);
    window.SetTestKeyPressed("LEFT_CONTROL", true);
    window.SendTestMouseButton(at, true, 0, InputMods::Control);
    window.SendTestCursor(at + glm::vec2(31.0f, 0.0f));
    WaitForPage();
    CHECK_MESSAGE(Setting("padding-top") == "50", "three pixels for each step");
    CHECK(Get<std::string>("data.ui.tag.text").empty());
    window.SendTestMouseButton(at + glm::vec2(31.0f, 0.0f), false);
    window.EnableTestInputOverrides(false);
    Settle();
    Key("Z", InputMods::Control);
    CHECK(Saved("css") == look);
}

TEST_CASE_FIXTURE(UIElement, "A color is picked, typed and taken from the page's own, and only its part of the rule changes")
{
    OpenBoxes();
    ClickPage(500.0f, 30.0f);
    Click("showControlGroup(\"Colors\")");
    CHECK(Setting("background-color") == "#ff0000");
    Click("pickColor(\"background-color\")");
    const auto press = [&](const std::string &part, float across, float down)
    {
        const Box box = Find("pressColor('" + part + "')", "mousedown");
        const glm::vec2 at(box.x + box.width * across, box.y + box.height * down);
        window.SendTestCursor(at);
        window.SendTestMouseButton(at, true);
        Settle();
        window.SendTestCursor(at + glm::vec2(1.0f, 0.0f));
        Settle();
        window.SendTestMouseButton(at, false);
        Settle();
    };
    press("hue", 0.3333f, 0.5f);
    const std::string green = Setting("background-color");
    CHECK_MESSAGE((green.size() == 7 && green.substr(0, 6) == "#00ff0"), green);
    press("solid", 0.5f, 0.5f);
    CHECK(Setting("background-color").rfind("rgba(", 0) == 0);
    Key("Z", InputMods::Control);
    CHECK(Setting("background-color") == green);
    press("field", 0.5f, 0.999f);
    press("field", 0.999f, 0.0f);
    CHECK_MESSAGE(Setting("background-color").substr(3, 2) == "ff", "black in between did not lose its hue");

    Click("useColor(\"#00ff00\")");
    CHECK(Saved("css") == Look("#ff0000", "#00ff00"));
    CHECK(ColorAt(0.5f, 0.05f, "#00ff00") == "#00ff00");
    Click("editControl(\"background-color\")");
    Type("x");
    Key("ENTER");
    CHECK(Get<std::string>("data.controls.error").find("#00ff00") != std::string::npos);
    Key("ESCAPE");

    Click("pickColor(\"border-color\")");
    CHECK_FALSE(Has("pickColor(\"none\")"));
    Click("useColor(\"#00ff00\")");
    CHECK(Saved("css").find("    border: 1px solid #00ff00;\n}") != std::string::npos);
}

TEST_CASE_FIXTURE(UIElement, "The selection stays with its element while the code before it changes")
{
    OpenBoxes();
    ClickPage(500.0f, 30.0f);
    REQUIRE(Get<int>("data.ui.element.htmlLine") == 5);
    ShowTab("HTML");
    ClickCode("menu");
    Key("ENTER");
    Type("<b></b>");
    REQUIRE(Await([&] { return Get<int>("data.ui.element.htmlLine") == 6; }));
    CHECK(Selected() == "body div.menu div.go");

    // Half a rule: the picture stays as it was, and nothing is written into code that isn't whole.
    ShowTab("CSS");
    ClickCode("1000px");
    Key("ENTER");
    Type("}} .new {");
    // The editor looks at the code a moment after the last key, however fast its frames are.
    CHECK(Await([&] { return Setting("width").empty(); }));
    WaitForPage();
    CHECK(Setting("width").empty());
    CHECK_FALSE(Get<std::string>("data.ui.element.note").empty());
}

TEST_CASE_FIXTURE(UIView, "The game's scene shows behind its page, from where the game looks, and the scene view stays as it was")
{
    State()->SetValue("data.scene.path", std::string("../res/scenes/EditorTest.yaml"));
    Click("openScene");
    const glm::vec2 view = Center(Find("onViewportClick($event)"));
    DragMouse(view, view + glm::vec2(80.0f, 20.0f), 1);
    const glm::vec3 moved = editor.GetCamera()->transform.Pos;
    SetScene("EditorTest.yaml");
    OpenView();
    CHECK(Get<bool>("data.ui.sceneOpen"));
    CHECK(editor.GetCamera()->transform.Pos != moved);
    const std::string behind = Picture();
    Click("setBehind('nothing')");
    CHECK(Picture() != behind);
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewScene\")");
    CHECK(editor.GetCamera()->transform.Pos == moved);
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("data tables");

namespace
{
    /// The example game with data tables, copied, with the editor's tables view open on it
    struct TablesView : EditorWindow
    {
        TemporaryDirectory folder{"imhotep-tables-view"};
        const std::filesystem::path game = std::filesystem::canonical(folder.Path()) / "game";

        TablesView()
        {
            std::filesystem::copy("../examples/data-tables", game, std::filesystem::copy_options::recursive);
            std::string still = ReadFile(File("things"));
            const std::string walk = "frames: 4 }";
            REQUIRE(still.find(walk) != std::string::npos);
            still.replace(still.find(walk), walk.size(), "frames: 4, fps: 0 }"); // Standing still, captures can be compared.
            WriteFile(File("things"), still);
            State()->SetValue("data.scene.path", game.string());
            Click("openScene");
            REQUIRE(Get<std::string>("data.scene.error") == "");
            Click("toggleMenu(\"view\")");
            Click("runMenuItem(\"viewTables\")");
            Open("things");
        }

        std::filesystem::path File(const std::string &table) const { return game / "tables" / (table + ".yaml"); }
        void Open(const std::string &table) { Click("openTable(\"" + table + "\")"); }
        void Pick(int row, const std::string &column) { Click("pickCell(\"" + std::to_string(row) + ":" + column + "\")"); }

        /// What the sheet says in a cell that shows
        std::string Cell(int row, const std::string &column) const
        {
            const std::string at = std::to_string(row) + ":" + column;
            for (const auto &[line, values] : Get<sol::table>("data.tables.rows"))
            {
                for (const auto &[place, cell] : values.as<sol::table>()["cells"].get<sol::table>())
                {
                    if (cell.as<sol::table>()["at"].get<std::string>() == at)
                    {
                        const std::string look = cell.as<sol::table>()["look"];
                        return cell.as<sol::table>()["text"].get<std::string>() + (look.find("wrong") != std::string::npos ? " (wrong)" : "");
                    }
                }
            }
            return "(not there)";
        }

        /// Names of the rows that show, with a space after each
        std::string Rows() const
        {
            std::string names;
            const auto rows = Get<sol::table>("data.tables.rows");
            for (size_t i = 1; i <= rows.size(); ++i)
            {
                names += rows[i]["cells"][1]["text"].get<std::string>() + " ";
            }
            return names;
        }

        std::string Selected() const { return Get<std::string>("data.tables.row") + " " + Get<std::string>("data.tables.column"); }
        size_t CountMistakes() const { return Get<sol::table>("data.tables.mistakes").size(); }
    };
}

TEST_CASE_FIXTURE(TablesView, "A new row is filled in from left to right, shows what is still missing, and is saved")
{
    CHECK(Rows() == "tower crate walker ");
    Pick(1, "moves");
    CHECK(Selected() == "crate moves");
    Click("addRow(false)");
    CHECK(Rows() == "tower crate new walker ");
    CHECK(CountMistakes() == 3); // Its label, picture and paint

    Type("barrel"); // Takes the place of the name that it got.
    Key("ENTER");
    CHECK(Selected() == "barrel label");
    Type("Barrel");
    Key("TAB");
    CHECK(Cell(2, "label") == "Barrel");
    CHECK(Selected() == "barrel picture");
    CHECK(Cell(2, "picture") == "missing (wrong)");
    Click("pickTablePicture(\"textures/placeholders/crate.png\")");
    CHECK(Cell(2, "picture") == ""); // The picture itself
    Key("RIGHT");
    CHECK(Selected() == "barrel paint");
    Click("chooseControl(\"paint=green\")");
    CHECK(Cell(2, "paint") == "green");
    CHECK(CountMistakes() == 0);

    CHECK(Get<bool>("data.tables.unsaved"));
    CHECK(ReadFile(File("things")).find("barrel") == std::string::npos);
    Key("S", InputMods::Control);
    CHECK_FALSE(Get<bool>("data.tables.unsaved"));
    CHECK(ReadFile(File("things")).find("\n\n  - name: barrel\n    label: Barrel\n    picture: textures/placeholders/crate.png\n    paint: green\n\n") != std::string::npos);
}

TEST_CASE_FIXTURE(TablesView, "What a table says shows in the scene view before it is saved")
{
    const auto show = [&](const std::string &item)
    {
        Click("toggleMenu(\"view\")");
        Click("runMenuItem(\"" + item + "\")");
    };
    show("viewScene");
    const std::string before = Picture();
    show("viewTables");
    CHECK(Get<std::string>("data.tables.name") == "things"); // As it was left
    Pick(0, "paint");
    Click("chooseControl(\"paint=orange\")");
    show("viewScene");
    const std::string after = Picture();
    CHECK(after != before);

    // Scripts can't use tables with mistakes, so they keep the last ones that had none.
    show("viewTables");
    Pick(0, "size");
    Type("no number");
    Key("ENTER");
    CHECK(CountMistakes() == 0); // A slider takes only numbers.
    CHECK(Get<std::string>("data.tables.error") == "size needs a number.");
    Pick(0, "label");
    Key("DELETE");
    CHECK(Cell(0, "label") == "missing (wrong)");
    show("viewScene");
    CHECK(Picture() == after);
    Click("setSceneSidebarTab('game')");
    Click("playInView");
    CHECK(Get<std::string>("data.play.problem") == doctest::Contains("things, tower, label: is missing"));
    CHECK_FALSE(Get<bool>("data.play.running"));

    // The file on the disk has the mistake, and the editor's unsaved text has it no more: that one plays.
    show("viewTables");
    Click("save");
    Key("Z", InputMods::Control);
    CHECK(CountMistakes() == 0);
    show("viewScene");
    Click("playInView");
    CAPTURE(Get<std::string>("data.play.status"));
    CHECK(Await([&] { return Get<std::string>("data.play.note") != "The game is starting."; }));
    CHECK(Get<std::string>("data.play.problem") == "");
    CHECK(Get<std::string>("data.play.note") == doctest::Contains("keyboard is the game's"));
    Click("stopPlay");
}

TEST_CASE_FIXTURE(TablesView, "Another name goes to every table that uses it, and one undo takes it back everywhere")
{
    const std::string colors = ReadFile(File("colors"));
    const std::string paints = ReadFile(File("paints"));
    Open("colors");
    Pick(2, "name");
    Type("navy");
    Key("ENTER");
    CHECK(Selected() == "navy label");
    Open("paints");
    CHECK(Cell(1, "parts") == "2 yellow, 1 navy");
    CHECK(CountMistakes() == 0);

    Key("Z", InputMods::Control);
    CHECK(Cell(1, "parts") == "2 yellow, 1 blue");
    Open("colors");
    CHECK(Rows() == "red yellow blue white ");
    CHECK_FALSE(Get<bool>("data.tables.unsaved"));
    Key("Y", InputMods::Control);
    CHECK(Rows() == "red yellow navy white ");
    Open("paints");
    CHECK(Cell(1, "parts") == "2 yellow, 1 navy");
    Key("Z", InputMods::Control);
    Click("toggleMenu(\"edit\")");
    CHECK_FALSE(Get<bool>("data.edit.canUndo"));
    Click("closeMenu");

    // One that others use stays.
    Open("colors");
    Pick(2, "name");
    Click("removeRow");
    CHECK(Rows() == "red yellow blue white ");
    CHECK(Get<std::string>("data.tables.error") == "Can't delete blue: green in paints, sky in paints use it.");
    CHECK(ReadFile(File("colors")) == colors);
    CHECK(ReadFile(File("paints")) == paints);
}

TEST_CASE_FIXTURE(TablesView, "Rows are copied, moved and deleted, and a slider is one step of undo, at 1x and 2x")
{
    for (const float ratio : {1.0f, 2.0f})
    {
        CAPTURE(ratio);
        window.SetSimulatedPixelRatio(ratio);
        Settle();
        Settle(); // The sheet fills the room that the page has for it.
        Pick(0, "name");
        Click("addRow(true)");
        CHECK(Rows() == "tower tower copy crate walker ");
        Key("ESCAPE");
        Click("moveRow(1)");
        CHECK(Rows() == "tower crate tower copy walker ");
        CHECK(Selected() == "tower copy name");

        for (int i = 0; i < 4; ++i) Key("RIGHT"); // It may be outside of what shows.
        Drag("size", 0.2f, 0.9f);
        const std::string size = Cell(2, "size");
        CHECK(std::atof(size.c_str()) > 1.5);
        CHECK(Selected() == "tower copy size");
        Key("Z", InputMods::Control);
        CHECK(Cell(2, "size") == "1");

        Pick(2, "name");
        Key("DELETE");
        CHECK(Rows() == "tower crate walker ");
        CHECK(Selected() == "walker name");
        for (int i = 0; i < 3; ++i) Key("Z", InputMods::Control);
        CHECK_FALSE(Get<bool>("data.tables.unsaved"));
    }
}

TEST_CASE_FIXTURE(TablesView, "Keys move over the sheet, and clicking elsewhere keeps what was typed")
{
    Pick(0, "name");
    for (const char *key : {"DOWN", "RIGHT", "RIGHT", "LEFT", "UP", "UP", "LEFT", "LEFT", "DOWN"}) Key(key);
    CHECK(Selected() == "crate name");
    Key("TAB");
    Key("F2");
    Type(" box");
    CHECK(Cell(1, "label") == "Crate"); // Not yet
    Pick(2, "seconds");
    CHECK(Cell(1, "label") == "Crate box");
    CHECK(Selected() == "walker seconds");
    Type("4");
    Key("ESCAPE");
    CHECK(Cell(2, "seconds") == "3");
    CHECK(Get<bool>("data.edit.canUndo"));

    // Fields that only some rows have come and go with the choice.
    Pick(2, "moves");
    Click("chooseControl(\"moves=stands\")");
    CHECK(Cell(2, "distance") == "");
    CHECK_FALSE(Has("grabControl(\"distance\")", "mousedown"));
    CHECK(CountMistakes() == 0);
}

TEST_CASE_FIXTURE(TablesView, "A mistake is found where it is, also when it was typed in the file")
{
    Click("toggleTableCode");
    CHECK(Get<bool>("data.code.shown"));
    CHECK(Get<std::string>("data.code.file") == "things.yaml");
    Pick(2, "paint");
    ClickCode("orange");
    Type("s");
    Await([&] { return CountMistakes() == 1; });
    CHECK(Cell(1, "paint") == "oranges (wrong)");
    Open("colors");
    CHECK(Get<std::string>("data.code.file") == "colors.yaml");
    Click("goToMistake(0)");
    CHECK(Get<std::string>("data.tables.name") == "things");
    CHECK(Selected() == "crate paint");
    Click("chooseControl(\"paint=orange\")");
    CHECK(CountMistakes() == 0);

    // A tab of the code opens its table, and so does a file that another program saves.
    Click("showCodeTab(\"" + File("paints").generic_string() + "\")");
    CHECK(Get<std::string>("data.tables.name") == "paints");
    const std::string paints = ReadFile(File("paints"));
    std::this_thread::sleep_for(std::chrono::milliseconds(20)); // Another time on the file
    WriteFile(File("paints"), paints + "  - name: pink\n    label: Pink\n    parts: { red: 1, white: 2 }\n");
    Await([&] { return Rows() == "orange green sky pink "; });
    CHECK(Rows() == "orange green sky pink ");
}

TEST_CASE_FIXTURE(TablesView, "Tables and columns can be made here, with links to other tables")
{
    State()->SetValue("data.tables.newTable", std::string("not/a name"));
    Click("createTable");
    CHECK(Get<std::string>("data.tables.error").find("letters") != std::string::npos);
    Click("focusInput('data.tables.newTable')");
    for (int i = 0; i < 10; ++i) Key("BACKSPACE");
    Type("shelves");
    Key("ENTER");
    CHECK(Get<std::string>("data.tables.name") == "shelves");
    CHECK(Rows() == "first ");
    CHECK(std::filesystem::exists(File("shelves")));

    const auto addColumn = [&](const std::string &name, const std::string &type)
    {
        Click("toggleNewColumn");
        Click("setColumnType(\"" + type + "\")");
        if (type == "references" || type == "amounts") Click("setColumnTarget(\"things\")");
        if (type == "choice")
        {
            Click("focusInput('data.tables.newOptions')");
            Type("wood, glass");
        }
        Click("focusInput('data.tables.newColumn')");
        Type(name);
        Key("ENTER");
        CHECK(Get<std::string>("data.tables.error") == "");
        CHECK(Selected() == "first " + name);
    };
    addColumn("holds", "references");
    Click("chooseControl(\"holds=crate\")");
    Click("chooseControl(\"holds=tower\")");
    CHECK(Cell(0, "holds") == "crate, tower");
    Click("chooseControl(\"holds=crate\")");
    CHECK(Cell(0, "holds") == "tower");
    addColumn("room", "amounts");
    Click("chooseControl(\"room/+=walker\")");
    Drag("room/walker", 0.1f, 0.5f);
    CHECK(Cell(0, "room") == "10 walker");
    addColumn("made_of", "choice");
    Click("chooseControl(\"made_of=glass\")");
    addColumn("open", "boolean");
    Key("ENTER"); // Flips it.
    CHECK(Cell(0, "open") == "yes");
    CHECK(CountMistakes() == 0);
    Click("save");
    CHECK(ReadFile(File("shelves")).find("  - name: first\n    label: First\n    holds: [tower]\n    room: { walker: 10 }\n    made_of: glass\n    open: true\n") != std::string::npos);
}

TEST_CASE_FIXTURE(TablesView, "A long, wide table scrolls, and the selected cell stays in view")
{
    std::string text = "columns:\n";
    for (int i = 0; i < 20; ++i) text += "  field" + std::to_string(i) + ": { type: text, optional: true }\n";
    text += "rows:\n";
    for (int i = 0; i < 100; ++i) text += "  - name: row " + std::to_string(i) + "\n";
    WriteFile(File("wide"), text);
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewScene\")");
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewTables\")");
    Open("wide");
    CHECK(Cell(0, "name") == "row 0");
    CHECK(Cell(99, "name") == "(not there)");
    CHECK(Cell(0, "field19") == "(not there)");
    window.SendTestCursor(Center(Find("leaveCell")));
    window.SendTestScroll({0.0f, -200.0f});
    Settle();
    CHECK(Cell(99, "name") == "row 99");
    CHECK(Get<int>("data.tables.below") == 0);
    window.SendTestScroll({-200.0f, 0.0f});
    Settle();
    CHECK(Cell(99, "field19") == "");
    CHECK(Cell(99, "name") == "row 99"); // Names always show.
    Key("DOWN");
    CHECK(Selected() == "row 1 name");
    CHECK(Cell(1, "name") == "row 1");
    for (int i = 0; i < 19; ++i) Key("RIGHT");
    CHECK(Cell(1, Get<std::string>("data.tables.column")) == "");
}

TEST_CASE_FIXTURE(TablesView, "The editor asks before unsaved tables are lost")
{
    Pick(0, "label");
    Type("Castle");
    Key("ENTER");
    Key("Q", InputMods::Control);
    REQUIRE(Get<bool>("data.quitDialog"));
    CHECK(Get<std::string>("data.code.allUnsaved") == "things.yaml");
    Click("saveAndQuit");
    CHECK_FALSE(open);
    CHECK(ReadFile(File("things")).find("label: Castle") != std::string::npos);
}

TEST_SUITE_END();

TEST_CASE_FIXTURE(EditorWindow, "An effect that can't be drawn says why, and the editor goes on")
{
    TemporaryDirectory folder("imhotep-editor-window");
    const auto path = folder.Path() / "Scene.yaml";
    std::string scene = ReadFile("../res/scenes/EditorTest.yaml");
    WriteFile(path, "effects:\n  - effect: Missing\n  - effect: Lens\n    curves: 0.5\n" + scene);
    State()->SetValue("data.scene.path", path.string());
    Click("openScene");
    REQUIRE(Get<std::string>("data.scene.currentPath") == path.string());
    Click("showInspectorTab('effects')");
    CHECK(Get<std::string>("data.controls.error") == doctest::Contains("shaders/effects/Missing.shader is missing"));
    CHECK(ReactiveUI::GetInstance().GetRenderedHTML() == doctest::Contains("Missing: problem"));
    Click("selectEffect(1)");
    CHECK(Get<std::string>("data.controls.error") == doctest::Contains("'Lens' has no setting 'curves'"));
    const std::string both = Picture();
    Click("selectEffect(0)");
    Click("removeEffect");
    CHECK_MESSAGE(Picture() == both, "the working effect must draw without the missing one");

    // A value that can't be read keeps the scene that is open.
    WriteFile(path, "effects:\n  - effect: Lens\n    curve: round\n" + scene);
    Click("discardAndOpenScene");
    CHECK(Get<std::string>("data.scene.error") == doctest::Contains("'Lens.curve' must be a number"));
    CHECK(open);
    CHECK(Picture() == both);
}

#ifndef _WIN32
TEST_SUITE_BEGIN("play");

namespace
{
    /// The example game with a script that writes down what happens to it, open in the editor.
    struct PlayingEditor : EditorWindow
    {
        TemporaryDirectory folder{"imhotep-editor-play"};
        const std::filesystem::path game = std::filesystem::canonical(folder.Path()) / "game";
        const std::filesystem::path scene = game / "scenes/Main.yaml";
        std::string sceneText;

        explicit PlayingEditor(const std::string &more = "")
        {
            std::filesystem::copy("../examples/game-folder", game, std::filesystem::copy_options::recursive);
            // Spinner's script, with the same settings but this in it.
            WriteFile(game / "scripts/Spinner.lua",
                      "EventQueue = {}\n"
                      "local ticks = 0\n"
                      "function HandleInput()\n"
                      "  while #EventQueue > 0 do\n"
                      "    local event = table.remove(EventQueue, 1)\n"
                      "    if event.type == InputTypes.KEY then log_info('key ' .. event.input .. ' in tick ' .. ticks) end\n"
                      "    if event.type == InputTypes.CLICK then log_info(string.format('clicked at %.0f %.0f', event.input.x, event.input.y)) end\n"
                      "  end\n"
                      "end\n"
                      "Spinner = { controls = { { key = 'degreesPerTick', label = 'Speed', min = 0, max = 5 } }, degreesPerTick = 1 }\n"
                      "function Spinner:ready()\n"
                      "  GameManager.camera.transform.Pos = vec3(0, 0, 14)\n"
                      "  GameManager.camera:SetYawPitch(90, 0)\n"
                      "  log_info('speed ' .. self.degreesPerTick)\n"
                      "end\n"
                      "local down = false\n"
                      "function Spinner:process()\n"
                      "  ticks = ticks + 1\n"
                      "  RotateEntity(self.__entityId, self.degreesPerTick, vec3(0, 1, 0))\n"
                      "  log_info('tick ' .. ticks .. '.')\n"
                      "  if GameManager.window:IsKeyPressed('D') ~= down then down = not down log_info('D is ' .. (down and 'down' or 'up')) end\n" +
                          more + "\nend\nreturn Spinner\n");
            sceneText = ReadFile(scene);
            State()->SetValue("data.scene.path", scene.string());
            Click("openScene");
            REQUIRE(Get<std::string>("data.scene.currentPath") == scene.generic_string());
        }

        /// What the game has written so far
        std::string Log() const
        {
            const auto status = Get<std::string>("data.play.status");
            const size_t at = status.find("Output: ");
            return at == std::string::npos ? "" : ReadFile(status.substr(at + 8));
        }

        int Ticks() const
        {
            const std::string log = Log();
            const size_t at = log.rfind("tick ");
            return at == std::string::npos || log.find('.', at) == std::string::npos ? 0 : std::atoi(log.c_str() + at + 5);
        }

        void StartPlaying()
        {
            Click("playInView");
            CAPTURE(Get<std::string>("data.play.problem"));
            REQUIRE(Get<bool>("data.play.inView"));
            const bool started = Await([&] { return Ticks() > 0; });
            CAPTURE(Log());
            REQUIRE(started);
        }

        /// Runs frames for a while without waiting for anything.
        void Pass(int milliseconds)
        {
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
            while (std::chrono::steady_clock::now() < end)
            {
                REQUIRE(editor.RunFrame());
            }
        }
    };
}

TEST_CASE_FIXTURE(PlayingEditor, "The open scene plays in the view as it is here, and stays as it is")
{
    // Not saved, and no file changes.
    Select("Spinner");
    Drag("degreesPerTick", 0.2f, 0.8f);
    REQUIRE(Get<bool>("data.scene.dirty"));
    const std::string speed = Setting("degreesPerTick");
    const std::string before = Picture();

    StartPlaying();
    CHECK(Log() == doctest::Contains("speed 4"));
    const std::string first = Picture();
    CHECK(first != before);
    CHECK_MESSAGE(Picture() != first, "the game must move");
    CHECK(Get<std::string>("data.play.problem") == "");

    Click("stopPlay");
    CHECK_FALSE(Get<bool>("data.play.running"));
    CHECK_FALSE(Get<bool>("data.play.inView"));
    CHECK(Setting("degreesPerTick") == speed);
    CHECK(Get<bool>("data.scene.dirty"));
    CHECK_MESSAGE(Picture() == before, "the scene is back");
    CHECK(ReadFile(scene) == sceneText);

    // The same keys start and stop it.
    Key("P", InputMods::Control);
    CHECK(Get<bool>("data.play.inView"));
    Key("P", InputMods::Control);
    CHECK_FALSE(Get<bool>("data.play.running"));
    CHECK(Picture() == before);
}

TEST_CASE_FIXTURE(PlayingEditor, "Keys and clicks go to the game, in its own places, until one clicks elsewhere")
{
    StartPlaying();
    window.SetTestKeyPressed("D", true);
    window.SendTestKey("D");
    CHECK(Await([&] { return Log().find("D is down") != std::string::npos; }));
    CHECK(Log() == doctest::Contains("key D"));
    CHECK(Log() != doctest::Contains("D is up"));
    window.SetTestKeyPressed("D", false);
    CHECK(Await([&] { return Log().find("D is up") != std::string::npos; }));
    // Esc would close the editor.
    Key("ESCAPE");
    CHECK(Await([&] { return Log().find("key ESCAPE") != std::string::npos; }));
    CHECK(open);

    // The middle of the view is the middle of the game's window, which is 1000 x 600.
    const glm::vec2 middle = Center(Find("onViewportClick($event)"));
    window.SendTestMouseButton(middle, true);
    window.SendTestMouseButton(middle, false);
    CHECK(Await([&] { return Log().find("clicked at ") != std::string::npos; }));
    const std::string log = Log();
    int x = 0, y = 0;
    REQUIRE(std::sscanf(log.c_str() + log.find("clicked at "), "clicked at %d %d", &x, &y) == 2);
    CHECK(x == doctest::Approx(500).epsilon(0.01));
    CHECK(y == doctest::Approx(300).epsilon(0.01));

    // A click on the editor takes the keys back.
    Click("setSceneSidebarTab('scene')");
    CHECK(Get<std::string>("data.play.note") == doctest::Contains("Click the game"));
    Key("K");
    Pass(300);
    CHECK(Log() != doctest::Contains("key K"));
}

TEST_CASE_FIXTURE(PlayingEditor, "A paused game stands still, and goes on for one tick at a time")
{
    StartPlaying();
    Key("P", InputMods::Control | InputMods::Shift);
    CHECK(Get<bool>("data.play.paused"));
    Pass(300);
    const int paused = Ticks();
    Pass(300);
    CHECK(Ticks() == paused);
    for (int step = 1; step <= 3; ++step)
    {
        Click("tickPlay");
        CHECK(Await([&] { return Ticks() == paused + step; }));
    }
    Pass(200);
    CHECK(Ticks() == paused + 3);

    // A key waits for the next tick. The game still has the keyboard after a click on Step.
    Key("J");
    Pass(200);
    CHECK(Log() != doctest::Contains("key J"));
    Key("P", InputMods::Control | InputMods::Alt);
    CHECK(Await([&] { return Log().find("key J in tick " + std::to_string(paused + 3)) != std::string::npos; }));

    // The pause doesn't count as time that the game must catch up with.
    Pass(400);
    Click("pausePlay");
    CHECK(Await([&] { return Ticks() > paused + 10; }));
    CHECK_FALSE(Get<bool>("data.play.paused"));

    // Step pauses a game that runs.
    Click("tickPlay");
    CHECK(Get<bool>("data.play.paused"));
}

TEST_CASE("An error in a script shows over the game, and a crash costs nothing in the editor")
{
    PlayingEditor editor("if ticks == 5 then error('Lorem ipsum') end\n"
                         "if GameManager.window:IsKeyPressed('X') then os.execute('kill -SEGV $PPID') end");
    editor.Select("Spinner");
    editor.Drag("degreesPerTick", 0.2f, 0.8f);
    const std::string before = editor.Picture();
    editor.StartPlaying();
    CHECK(editor.Await([&] { return editor.Get<std::string>("data.play.problem").find("Lorem ipsum") != std::string::npos; }));
    CHECK(editor.Get<bool>("data.play.inView"));

    editor.window.SetTestKeyPressed("X", true);
    editor.window.SendTestKey("X");
    CHECK(editor.Await([&] { return !editor.Get<bool>("data.play.running"); }));
    CHECK(editor.open);
    CHECK_FALSE(editor.Get<bool>("data.play.inView"));
    CHECK(editor.Get<std::string>("data.play.problem") == doctest::Contains("crashed"));
    CHECK(editor.Get<bool>("data.scene.dirty"));
    editor.window.SetTestKeyPressed("X", false);
    editor.Click("closePlayProblem");
    CHECK(editor.Get<std::string>("data.play.problem") == "");
    CHECK(editor.Picture() == before);
}

TEST_CASE("A game that hangs can be stopped")
{
    PlayingEditor editor("if ticks == 5 then while true do end end");
    editor.StartPlaying();
    editor.Pass(300);
    CHECK(editor.Get<bool>("data.play.running"));
    editor.Click("stopPlay");
    CHECK_FALSE(editor.Get<bool>("data.play.running"));
}

TEST_CASE("A game that closes its window leaves the view without a word")
{
    PlayingEditor editor("if ticks == 5 then GameManager.window:CloseWindow() end");
    editor.Click("playInView");
    CHECK(editor.Await([&] { return !editor.Get<bool>("data.play.running"); }));
    CHECK_FALSE(editor.Get<bool>("data.play.inView"));
    CHECK(editor.Get<std::string>("data.play.problem") == "");
}

TEST_CASE_FIXTURE(PlayingEditor, "Code that isn't saved plays too")
{
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewUI\")");
    REQUIRE(Get<std::string>("data.ui.error") == "");
    const auto page = game / "ui/templates/hud.html";
    const std::string saved = ReadFile(page);
    ClickCode("data.text");
    Type("<div>{{ unsaved_mark() }}</div>"); // No such function, so the game says so.
    REQUIRE(Get<bool>("data.code.unsaved"));
    Key("P", InputMods::Control);
    CHECK(Get<std::string>("data.activeView") == "scene");
    CHECK(Await([&] { return Log().find("unsaved_mark") != std::string::npos; }));
    CHECK(ReadFile(page) == saved);
}

TEST_CASE_FIXTURE(PlayingEditor, "A new scene without a file plays")
{
    State()->SetValue("data.scene.name", std::string("Lorem"));
    Click("newScene");
    REQUIRE(Get<std::string>("data.scene.currentPath") == "");
    Click("playInView");
    CHECK(Get<std::string>("data.play.problem") == "");
    CHECK(Await([&] { return Log().find("Scene 'Lorem' loaded") != std::string::npos; }));
    CHECK(Get<bool>("data.play.running"));
    CHECK_FALSE(std::filesystem::exists(game / "scenes/not-saved-yet.yaml"));
}

TEST_SUITE_END();
#endif
