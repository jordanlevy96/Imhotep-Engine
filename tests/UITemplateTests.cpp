/** @file UITemplateTests.cpp Headless tests for TemplateParser, LuaUIState scopes and ReactiveUI dispatch. */
#include "controllers/ScriptManager.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"
#include "systems/ReactiveUI.h"
#include "systems/TemplateParser.h"

#include <cstdio>
#include <string>

namespace
{
    /// Load a state table from Lua source via a temp file (LuaUIState loads files).
    std::shared_ptr<LuaUIState> MakeState(const std::string &source)
    {
        const std::string path = "ui-template-test-state.lua";
        WriteFile(path, source);
        auto state = std::make_shared<LuaUIState>();
        const bool loaded = state->LoadStateFile(path);
        std::remove(path.c_str());
        REQUIRE_MESSAGE(loaded, "state failed to load");
        return state;
    }

    std::string Render(const std::string &html, LuaUIState &state, TemplateParser *parserOut = nullptr)
    {
        TemplateParser local;
        TemplateParser &parser = parserOut ? *parserOut : local;
        parser.Parse("<html><body>" + html + "</body></html>");
        return parser.Evaluate(state);
    }

    const std::string kState = R"LUA(
return {
    data = {
        title = "A <b>bold</b> & \"quoted\" title",
        prefix = "#",
        empty = nil,
        flag = false,
        items = {
            { id = 1, name = "one", tags = { "a", "b" } },
            { id = 2, name = "two's", tags = { "c" } },
            { id = 3, name = "three)", tags = {} },
        },
        big = 12345678901,
    },
    methods = {},
}
)LUA";
}

int main(int argc, char **argv)
{
    ScriptManager::GetInstance().GetLuaState().open_libraries(sol::lib::base, sol::lib::math, sol::lib::string,
                                                              sol::lib::table);
    return RunLoggedTests(argc, argv, "logs/ui-template-tests.log");
}

TEST_CASE("Interpolation is escaped, raw text is not")
{
    auto state = MakeState(kState);
    std::string out = Render("<p>{{ data.title }}</p><p>&lt;tag&gt; &amp;</p>"
                             "<style>.a > .b { color: red; }</style>",
                             *state);
    CHECK(out == doctest::Contains("A &lt;b&gt;bold&lt;/b&gt; &amp; &quot;quoted&quot; title"));
    CHECK(out == doctest::Contains("<p>&lt;tag&gt; &amp;</p>"));
    CHECK(out == doctest::Contains(".a > .b { color: red; }")); // raw text is not escaped
}

TEST_CASE("v-html is raw")
{
    auto state = MakeState(kState);
    std::string out = Render("<div v-html=\"data.title\"></div>", *state);
    CHECK(out == doctest::Contains("A <b>bold</b>"));
}

TEST_CASE("v-for scopes every directive")
{
    auto state = MakeState(kState);
    std::string out = Render(
        "<ul><li v-for=\"(item, i) in data.items\" :class=\"{ 'is-first': i == 1, odd: item.id % 2 == 1 }\">"
        "{{ data.prefix }}{{ i }} {{ item.name:upper() }}"
        "<span v-if=\"item.id == 2\">second</span>"
        "<b v-for=\"tag in item.tags\">{{ item.id }}{{ tag }}</b>"
        "</li></ul>",
        *state);
    // Order, index variable, global lookups and method calls inside the loop
    CHECK(out == doctest::Contains("#1 ONE"));
    CHECK(out == doctest::Contains("#2 TWO'S"));
    CHECK(out == doctest::Contains("#3 THREE)"));
    CHECK_MESSAGE(out.find("#1 ONE") < out.find("#2 TWO'S"), "v-for did not iterate in array order");
    CHECK_MESSAGE(out.find("#2 TWO'S") < out.find("#3 THREE)"), "v-for did not iterate in array order");
    // Object-syntax :class with quoted, hyphenated key
    CHECK(out == doctest::Contains("class=\"is-first odd\""));
    CHECK(out == doctest::Contains("class=\"odd\""));
    // v-if and nested v-for inside a loop
    CHECK(out == doctest::Contains("<span>second</span>"));
    CHECK(out != doctest::Contains("v-if"));
    CHECK(out == doctest::Contains("<b>1a</b><b>1b</b>"));
    CHECK(out == doctest::Contains("<b>2c</b>"));
    CHECK(out != doctest::Contains("{{"));
}

TEST_CASE("Loop values become literals in event handlers")
{
    auto state = MakeState(kState);
    TemplateParser parser;
    Render("<div v-for=\"item in data.items\" @click=\"pick(item.id)\" @mouseenter=\"hover(item.name)\""
           " @mouseleave=\"other(notitem.id, 'item.id')\"></div>",
           *state, &parser);
    bool sawNumber = false, sawQuoted = false, sawParen = false, untouched = false;
    for (const auto &[id, handlers] : parser.GetEventHandlers())
    {
        for (const auto &[type, expr] : handlers)
        {
            sawNumber = sawNumber || expr == "pick(2)";
            sawQuoted = sawQuoted || expr == "hover(\"two's\")";
            sawParen = sawParen || expr == "hover(\"three)\")";
            untouched = untouched || expr == "other(notitem.id, 'item.id')";
        }
    }
    CHECK_MESSAGE(sawNumber, "numeric loop field not substituted");
    CHECK_MESSAGE(sawQuoted, "string loop field not quoted");
    CHECK_MESSAGE(sawParen, "string with ')' not quoted");
    CHECK_MESSAGE(untouched, "substitution touched other identifiers or string literals");
}

TEST_CASE("A field of a loop value that isn't a table is nil in an event handler")
{
    auto state = MakeState(R"(return { data = { names = { "a" } }, methods = {} })");
    TemplateParser parser;
    Render("<p v-for=\"name in data.names\" @click=\"pick(name.id.first)\">x</p>", *state, &parser);
    REQUIRE(parser.GetEventHandlers().size() == 1);
    CHECK(parser.GetEventHandlers().begin()->second.at("click") == "pick(nil)");
}

TEST_CASE("Attribute bindings and void elements")
{
    auto state = MakeState(kState);
    std::string out = Render("<input :value=\"data.big\" :disabled=\"data.flag\" :title=\"data.empty\">"
                             "<hr><img src=\"x.png\" alt=\"{{ data.title }}\">",
                             *state);
    CHECK(out == doctest::Contains("value=\"12345678901\""));
    CHECK(out != doctest::Contains("disabled"));
    CHECK(out != doctest::Contains("title="));
    CHECK(out != doctest::Contains("</hr>"));
    CHECK(out != doctest::Contains("</input>"));
    CHECK(out == doctest::Contains("alt=\"A &lt;b&gt;bold&lt;/b&gt; &amp; &quot;quoted&quot; title\""));
}

TEST_CASE("Broken expressions do not throw")
{
    auto state = MakeState(kState);
    std::string out = Render("<p>{{ data.items[ }}</p><p v-for=\"x in data.missing\">{{ x }}</p>"
                             "<p v-for=\"bad syntax\"></p><p>ok</p>",
                             *state);
    CHECK(out == doctest::Contains("<p></p>"));
    CHECK(out == doctest::Contains("<p>ok</p>"));
}

TEST_CASE("v-for scopes unwind")
{
    auto state = MakeState(kState);
    Render("<p v-for=\"item in data.items\">{{ item.id }}</p>", *state);
    // After evaluation, "item" must no longer resolve (scope popped).
    CHECK_MESSAGE(state->EvaluateAsString("item") == "", "v-for scope leaked after evaluation");
    CHECK_MESSAGE(state->EvaluateAsString("data.prefix") == "#", "state lookup broken after scopes");
}

TEST_CASE("A handler with an argument gets the event after it")
{
    auto state = MakeState(kState);
    std::string received;
    state->GetValue("methods").as<sol::table>()["grab"] = [&](sol::table, std::string value, sol::table event)
    { received = value + " " + event["type"].get<std::string>() + " " + std::to_string(event["across"].get<int>()); };
    ReactiveUI &ui = ReactiveUI::GetInstance();
    ui.BindLuaState(state);
    ReactiveUI::EventData event{};
    event.across = 1.0f;
    event.eventType = "mousedown";
    ui.DispatchEvent("mousedown", "grab('knob')", event);
    ui.UnbindLuaState();
    CHECK(received == "knob mousedown 1");
}

TEST_CASE("Dispatch parses nested parentheses")
{
    auto state = MakeState(kState);
    std::string received;
    state->GetValue("methods").as<sol::table>()["pick"] = [&](sol::table, std::string value) { received = value; };
    ReactiveUI &ui = ReactiveUI::GetInstance();
    ui.BindLuaState(state);
    ui.DispatchEvent("click", " pick(\"three)\") ", {});
    ui.UnbindLuaState();
    CHECK_MESSAGE(received == "three)", "handler received '", received, "'");
}
