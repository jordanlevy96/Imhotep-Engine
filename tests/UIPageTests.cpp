/** @file UIPageTests.cpp A UI page while it is edited: mistakes in its files, its screens and its values. No window. */
#include "controllers/ScriptManager.h"
#include "editor/CodeLanguage.h"
#include "editor/PageSource.h"
#include "editor/UIPage.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"
#include "util/SourceText.h"

#include <algorithm>
#include <string>

namespace
{
    const std::string Resources = std::string(IMHOTEP_SOURCE_DIR) + "/res/";

    /// "line text" of each mistake, one per line
    std::string Say(const std::vector<CodeMistake> &mistakes)
    {
        std::string text;
        for (const auto &mistake : mistakes)
        {
            text += std::to_string(mistake.line) + " " + mistake.text + "\n";
        }
        return text;
    }

    std::string InHtml(const std::string &html) { return Say(PageSource::Read(html).mistakes); }

    /// Three files of a page in a folder of the test's own
    struct PageFixture
    {
        TemporaryDirectory folder{"imhotep-ui-page"};
        UIPage::Files files{(folder.Path() / "menu.html").generic_string(), (folder.Path() / "menu.css").generic_string(),
                            (folder.Path() / "menu.lua").generic_string()};
        const std::string html = "<html>\n<head></head>\n<body>\n"
                                 "<!-- Main menu -->\n<div v-if=\"data.screen == 'menu'\" class=\"menu\">{{ data.title }}</div>\n"
                                 "<div v-if=\"data.lives == 0\" id=\"over\">Lorem {{ data.player.name }}</div>\n"
                                 "<div v-if=\"data.screen == 'bag' and data.open\" class=\"bag big\"><p v-if=\"data.open\">Ipsum</p></div>\n"
                                 "<div v-for=\"item in data.items\"><b v-if=\"item.on\">{{ item.name }}</b></div>\n"
                                 "</body>\n</html>\n";
        const std::string css = ".menu { z-index: 5; }\n#over { color: red; }\n.bag { z-index: 1; }\n";
        const std::string lua = "return {\n    data = {\n        title = \"Dolor\",\n        screen = \"menu\",\n        lives = 3,\n"
                                "        open = false,\n        unused = 1,\n        player = { name = \"Sit\" },\n"
                                "        items = { { on = true, name = \"Amet\" } }\n    },\n    methods = {}\n}\n";
        UIPage page;

        PageFixture()
        {
            WriteFile(files.html, html);
            WriteFile(files.css, css);
            WriteFile(files.lua, lua);
            page.Open(files);
        }
        ~PageFixture()
        {
            for (const auto &path : {files.html, files.css, files.lua}) SourceText::ClearDraft(path);
        }

        /// Types something else in place of a part of a file, without saving.
        void Change(const std::string &path, std::string text, const std::string &from, const std::string &to)
        {
            const size_t at = text.find(from);
            REQUIRE(at != std::string::npos);
            SourceText::SetDraft(path, text.replace(at, from.size(), to));
            page.Reload();
        }

        /// The screens that show, each with a space after it
        std::string Shown() const
        {
            std::string names;
            for (const auto &screen : page.GetScreens())
            {
                names += screen.shown ? screen.name + " " : "";
            }
            return names;
        }

        std::string Value(const std::string &key) const
        {
            for (const auto &setting : page.GetValues())
            {
                if (setting.control.key == key) return setting.value + (setting.authored ? " changed" : "");
            }
            return "none";
        }
    };
}

int main(int argc, char **argv)
{
    ScriptManager::GetInstance().GetLuaState().open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table);
    return RunLoggedTests(argc, argv, "logs/ui-page-tests.log");
}

TEST_CASE("Unfinished HTML is found at the line where it is")
{
    CHECK(InHtml("<div>\n  <p>1 < 2 & \"so\"\n  <br>\n  <img src=x />\n</div>\n<li>a<li>b").empty());
    CHECK(InHtml("<style>a > b { }</style><!-- <div> -->").empty());

    CHECK(InHtml("<div\n  class=\"a\"\n<b>x</b></div>") == "1 This <div has no >.\n");
    CHECK(InHtml("<b>\n<div class=\"a>\n<i class=\"b\">x</i>\n</div></b>") == "2 A quote is missing here.\n");
    CHECK(InHtml("<b>\n<div class=\"a>x</div></b>") == "2 This quote has no end.\n");
    CHECK(InHtml("<b>x</b") == "1 This </b has no >.\n");
    CHECK(InHtml("a\n<!-- b") == "2 This <!-- has no -->.\n");
    CHECK(InHtml("a\n{{ b }\n{{ c }}") == "2 This {{ has no }}.\n");
    CHECK(InHtml("a\n</div>") == "2 This </div> has no <div>.\n");
    CHECK(InHtml("<ul v-for=\"a b\"></ul>") == doctest::Contains("item in list"));
}

TEST_CASE("A missing end is shown at its own element, not at the one that is left over")
{
    CHECK(InHtml("<div>\n  <div>\n    <span>x</span>\n  </div>\n  <div>\n    y\n</div>") == "5 This <div> has no </div>.\n");
    CHECK(InHtml("<div>\n  <div>\n  </div>\n  </div>\n</div>") == "4 This </div> has no <div>.\n");
    // How far in lines are is only a hint, and no mistake by itself.
    CHECK(InHtml("<div>\n<div>\n    </div>\n      </div>").empty());
    CHECK(InHtml("<div><div>\n</div>") == "1 This <div> has no </div>.\n");
}

TEST_CASE("Elements know their line, comment, attributes and what they are in")
{
    const auto page = PageSource::Read("<!-- Menu -->\n<div\n  id=\"a\" :class=\"{on: data.x, off: f('a, b')}\">\n  <b @click=\"go(1)\">{{ data.y }}</b>\n</div>");
    REQUIRE(page.elements.size() == 2);
    CHECK(page.elements[0].comment == "Menu");
    CHECK(page.elements[0].line == 2);
    CHECK(page.elements[0].Find("id")->value == "a");
    CHECK(page.elements[1].parent == 0);
    CHECK(page.elements[1].comment.empty());
    REQUIRE(page.expressions.size() == 3);
    CHECK(page.expressions[0].text == "data.x");
    CHECK(page.expressions[0].decides);
    CHECK(page.expressions[1].text == "f('a, b')");
    CHECK(page.expressions[2].text == "data.y");
    CHECK(page.expressions[2].line == 4);
    CHECK(page.handlers[0].text == "go(1)");
}

TEST_CASE("Unfinished CSS is found at the line where it is")
{
    const auto mistakes = [](const std::string &css) { return Say(StyleSource::Read(css).mistakes); };
    const auto warnings = [](const std::string &css) { return Say(StyleSource::Read(css).warnings); };
    const std::string good = "/* { */\na, b:hover { color: red; margin: 0 }\n@media (min-width: 1px) { a { b: c; } }\n";
    CHECK(mistakes(good).empty());
    CHECK(warnings(good).empty());
    CHECK(mistakes("a {\n  b: c;\nd {\n  e: f;\n}\n") == "1 This { has no }.\n");
    CHECK(mistakes("a { }\n}\n") == "2 This } has no {.\n");
    CHECK(mistakes("a {\n") == "1 This { has no }.\n");
    CHECK(mistakes("\n/* a") == "2 This /* has no */.\n");
    CHECK(warnings("a {\n  color\n}") == "2 Write it as \"name: value;\".\n");
    CHECK(warnings("a {\n  color: red\n  margin: 0;\n}") == doctest::Contains("2 This line has no ;"));
    CHECK(warnings("a {\n  col\n  margin: 0;\n}") == doctest::Contains("2 This line has no ;"));

    CHECK(StyleSource::LayerOf(".a:hover { z-index: 1; } .ab { z-index: 2; } .a { top: 0; z-index: 30; }", "a") == 30);
    CHECK(StyleSource::LayerOf(".a { top: 0; } .b { z-index: 2; }", "a") == 0);
}

TEST_CASE_FIXTURE(PageFixture, "A page is made from its files, and from what is typed before it is saved")
{
    CHECK(page.GetHTML() == doctest::Contains("Dolor"));
    CHECK(page.GetHTML() == doctest::Contains("z-index: 5"));
    CHECK_FALSE(page.IsBehind());

    Change(files.html, html, "{{ data.title }}", "<i>{{ data.title }}</i>!");
    CHECK(page.GetHTML() == doctest::Contains(">Dolor</i>!"));
    Change(files.css, css, "z-index: 5", "z-index: 6");
    CHECK(page.GetHTML() == doctest::Contains("z-index: 6"));
    Change(files.lua, lua, "Dolor", "Elit");
    CHECK(page.GetHTML() == doctest::Contains(">Elit</i>!"));
    CHECK(ReadFile(files.html) == html);
}

TEST_CASE_FIXTURE(PageFixture, "While a file is unfinished, the page stays as it was and the mistake has its line")
{
    const std::string whole = page.GetHTML();
    Change(files.html, html, "</div>\n<div v-for", "</di\n<div v-for");
    CHECK(page.GetHTML() == whole);
    CHECK(page.IsBehind());
    CHECK(page.GetMistakes(files.html).at(0).line == 7);
    CHECK_MESSAGE(page.GetScreens().size() == 3, "the screens are still those of the page that shows");
    SourceText::ClearDraft(files.html);
    page.Reload();
    CHECK_FALSE(page.IsBehind());

    Change(files.css, css, "color: red;", "color: blue\n top: 1px;");
    CHECK_MESSAGE(page.GetHTML() == whole, "a line without its ; yet");
    CHECK(page.GetMistakes(files.css).at(0).line == 2);
    WriteFile(files.css, SourceText::Read(files.css));
    SourceText::ClearDraft(files.css);
    page.Reload();
    CHECK_MESSAGE(page.GetHTML() == doctest::Contains("blue"), "saved like that, it shows as in the game");
    WriteFile(files.css, css);
    page.Reload();

    Change(files.css, css, "red; }", "red;");
    CHECK(page.GetHTML() == whole);
    CHECK(page.GetMistakes(files.css).at(0).line == 2);
    SourceText::SetDraft(files.css, "");
    page.Reload();
    CHECK(Say(page.GetMistakes(files.css)) == doctest::Contains("empty style file"));
    SourceText::ClearDraft(files.css);

    Change(files.lua, lua, "lives = 3,", "lives = = 3,");
    CHECK(page.GetHTML() == whole);
    CHECK(Say(page.GetMistakes(files.lua)) == doctest::Contains("5 unexpected symbol near '='"));
    Change(files.lua, lua, "return {", "while true do end return {");
    CHECK_MESSAGE(Say(page.GetMistakes(files.lua)) == doctest::Contains("1 This never ends."), "the editor must not hang");
    Change(files.lua, lua, "return {", "return 1 --{");
    CHECK(page.GetMistakes(files.lua).size() == 1);
    CHECK(page.GetHTML() == whole);
}

TEST_CASE_FIXTURE(PageFixture, "Lua in the page that can't work is marked, and the rest of the page shows")
{
    Change(files.html, html, "{{ data.title }}", "{{ data.titel }}\n<b @click=\"go\">{{ data.title .. }}</b>{{ data.title }}");
    CHECK(page.GetHTML() == doctest::Contains("Dolor"));
    CHECK_FALSE(page.IsBehind());
    const std::string said = Say(page.GetMistakes(files.html));
    CHECK(said == doctest::Contains("5 menu.lua has no titel in its data."));
    CHECK(said == doctest::Contains("6 menu.lua has no go in its methods."));
    CHECK(said == doctest::Contains("6 unexpected symbol near <eof>"));
}

TEST_CASE_FIXTURE(PageFixture, "A screen shows with as few other changes as it can")
{
    REQUIRE(page.GetScreens().size() == 3);
    CHECK(page.GetScreens()[0].line == 5);
    CHECK(Shown() == "Main menu ");

    // The menu would lie over it, so that goes too.
    CHECK(page.ShowScreen(1));
    CHECK(Shown() == "over ");
    CHECK(Value("lives") == "0 changed");
    CHECK(page.ShowScreen(2));
    CHECK(Shown() == "bag ");
    CHECK(Value("screen") == "bag changed");
    CHECK(Value("open") == "true changed");
    CHECK(page.GetHTML() == doctest::Contains("Ipsum"));
    CHECK(page.ShowScreen(0));
    CHECK(Shown() == "Main menu ");

    Change(files.html, html, "data.lives == 0", "data.lives > 1000 and data.lives < 1000");
    const std::string before = Shown();
    CHECK_FALSE(page.ShowScreen(1));
    CHECK_MESSAGE(Shown() == before, "nothing changes for a screen that can't show");
}

TEST_CASE_FIXTURE(PageFixture, "Values can be changed for this view, and outlast edits of the files")
{
    CHECK(Value("title") == "Dolor");
    CHECK(Value("player.name") == "Sit");
    CHECK_MESSAGE(Value("unused") == "none", "only what the page uses is listed");
    CHECK_MESSAGE(Value("item.name") == "none", "names of a loop are no values");
    const auto values = page.GetValues();
    CHECK_MESSAGE(values[0].control.key == "screen", "what decides what shows comes first, in the order of the file");
    CHECK(values[0].control.group == "What shows");

    std::string error;
    CHECK(page.SetValue("title", "<Consectetur>", error));
    CHECK(page.GetHTML() == doctest::Contains("&lt;Consectetur&gt;"));
    CHECK_FALSE(page.SetValue("lives", "many", error));
    CHECK(error == "lives needs a number.");
    CHECK(page.SetValue("lives", "0", error));
    CHECK(page.SetValue("player.name", "Tempor", error));
    CHECK(page.GetHTML() == doctest::Contains("Lorem Tempor"));

    Change(files.lua, lua, "\"Dolor\"", "\"Dolor\", more = 2");
    CHECK(Value("title") == "<Consectetur> changed");
    CHECK(Value("lives") == "0 changed");
    CHECK(page.SetValue("title", std::nullopt, error));
    CHECK(Value("title") == "Dolor");
    Change(files.lua, lua, "lives = 3", "lives = \"three\"");
    CHECK_MESSAGE(Value("lives") == "three", "a value of another kind starts anew");
}

TEST_CASE("The pages that come with the engine have no mistakes, and each of their screens can be shown")
{
    struct Page
    {
        std::string folder, name;
        size_t screens;
    };
    for (const auto &[folder, name, count] : {Page{"games/vaporqube/ui/", "game", 5}, Page{"ui/", "clock_demo", 0},
                                              Page{"ui/", "graphics_demo", 0}, Page{"ui/", "terrain", 0}, Page{"ui/", "event_test", 0}})
    {
        CAPTURE(name);
        UIPage page;
        const UIPage::Files files{Resources + folder + "templates/" + name + ".html", Resources + folder + "styles/" + name + ".css",
                                  Resources + folder + "state/" + name + ".lua"};
        page.Open(files);
        CHECK_FALSE(page.IsBehind());
        for (const auto &path : {files.html, files.css, files.lua})
        {
            CHECK(Say(page.GetMistakes(path)) == "");
        }
        CHECK(page.GetScreens().size() >= count);
        for (size_t i = 0; i < page.GetScreens().size(); ++i)
        {
            CAPTURE(page.GetScreens()[i].name);
            CHECK(page.ShowScreen(i));
            CHECK(page.GetScreens()[i].shown);
        }
    }
}

TEST_CASE("Every letter of a file gets a color, also while it is unfinished")
{
    const auto check = [](const std::string &path)
    {
        const CodeLanguage &language = CodeLanguage::Of(path);
        const std::string text = ReadFile(path);
        REQUIRE_FALSE(text.empty());
        for (size_t size = 0; size <= text.size(); size += 7)
        {
            REQUIRE(language.colors(text.substr(0, size)).size() == size);
        }
        REQUIRE(language.colors(text).find_first_not_of(" cdktnf") == std::string::npos);
    };
    check(Resources + "games/vaporqube/ui/templates/game.html");
    check(Resources + "games/vaporqube/ui/styles/game.css");
    check(Resources + "games/vaporqube/ui/state/game.lua");

    CHECK(ColorHtml("<b v-if=\"a\" id='c'>{{ d }}</b>") == "kk dddd fff tt nnnkfffffffkkkk");
    CHECK(ColorCss(".a { top: 1px; }").substr(0, 13) == "kk   ttt  nnn");
    CHECK(ColorLua("return \"a\" -- b").substr(0, 15) == "kkkkkk nnn cccc");
    CHECK(ColorYaml("rows:\n- a b: { c: \"#1\" } # d") == "kkkk    ttt    t  nnnn   ccc");
}
