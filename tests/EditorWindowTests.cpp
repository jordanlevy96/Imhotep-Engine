/** @file EditorWindowTests.cpp The editor in a real window, driven through its input handlers. Needs a display. */
#include "controllers/WindowManager.h"
#include "editor/Editor.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"
#include "systems/HTMLRendererMT.h"
#include "systems/ReactiveUI.h"

#include <chrono>
#include <string>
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

        /// Leaves an unsaved change in a scene file of the test's own.
        void EditCopyOfScene(const std::filesystem::path &path)
        {
            std::filesystem::copy_file("../res/scenes/EditorTest.yaml", path);
            State()->SetValue("data.scene.path", path.string());
            Click("openScene");
            REQUIRE(Get<std::string>("data.scene.currentPath") == path.string());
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
    Click("toggleMenu(\"view\")");
    checkPage();
    Click("runMenuItem(\"viewUI\")");
    checkPage();
}

TEST_CASE_FIXTURE(EditorWindow, "The UI templates view lists templates and opens one")
{
    Click("toggleMenu(\"view\")");
    Click("runMenuItem(\"viewUI\")");
    CHECK(Has("createTemplate"));
    Click("createTemplate");
    CHECK(Get<std::string>("data.uiEditor.errorMessage") == "Template name is empty");

    Click("selectTemplate(\"clock_demo\")");
    CHECK(Get<std::string>("data.uiEditor.currentTemplate") == "clock_demo");
    CHECK(Get<std::string>("data.uiEditor.htmlCode") == doctest::Contains("togglePause"));
    CHECK(Has("saveTemplate"));
    Click("previewTemplate");
    CHECK(ReactiveUI::GetInstance().GetRenderedHTML() == doctest::Contains("data-preview-id"));
    Click("switchTab('css')");
    CHECK(ReactiveUI::GetInstance().GetRenderedHTML() != doctest::Contains("data-preview-id"));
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
