/** @file UITemplateTests.cpp Headless tests for TemplateParser, LuaUIState scopes and ReactiveUI dispatch. */
#include "controllers/ScriptManager.h"
#include "systems/ReactiveUI.h"
#include "systems/TemplateParser.h"
#include "util/Logger.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    int g_passed = 0;
    int g_failed = 0;

    void Require(bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    void RequireContains(const std::string &haystack, const std::string &needle)
    {
        if (haystack.find(needle) == std::string::npos)
            throw std::runtime_error("expected to find '" + needle + "' in:\n" + haystack);
    }

    void RequireMissing(const std::string &haystack, const std::string &needle)
    {
        if (haystack.find(needle) != std::string::npos)
            throw std::runtime_error("did not expect '" + needle + "' in:\n" + haystack);
    }

    void Run(const char *name, void (*fn)())
    {
        try
        {
            fn();
            std::cout << "  PASS: " << name << '\n';
            g_passed++;
        }
        catch (const std::exception &e)
        {
            std::cout << "  FAIL: " << name << " - " << e.what() << '\n';
            g_failed++;
        }
    }

    /// Load a state table from Lua source via a temp file (LuaUIState loads files).
    std::shared_ptr<LuaUIState> MakeState(const std::string &source)
    {
        const std::string path = "ui-template-test-state.lua";
        {
            std::ofstream out(path);
            out << source;
        }
        auto state = std::make_shared<LuaUIState>();
        const bool loaded = state->LoadStateFile(path);
        std::remove(path.c_str());
        Require(loaded, "state failed to load");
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

    void EscapesInterpolationAndEntities()
    {
        auto state = MakeState(kState);
        std::string out = Render("<p>{{ data.title }}</p><p>&lt;tag&gt; &amp;</p>"
                                 "<style>.a > .b { color: red; }</style>",
                                 *state);
        RequireContains(out, "A &lt;b&gt;bold&lt;/b&gt; &amp; &quot;quoted&quot; title");
        RequireContains(out, "<p>&lt;tag&gt; &amp;</p>");
        RequireContains(out, ".a > .b { color: red; }"); // raw text is not escaped
    }

    void VHtmlIsRaw()
    {
        auto state = MakeState(kState);
        std::string out = Render("<div v-html=\"data.title\"></div>", *state);
        RequireContains(out, "A <b>bold</b>");
    }

    void VForScopesEveryDirective()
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
        RequireContains(out, "#1 ONE");
        RequireContains(out, "#2 TWO'S");
        RequireContains(out, "#3 THREE)");
        Require(out.find("#1 ONE") < out.find("#2 TWO'S") && out.find("#2 TWO'S") < out.find("#3 THREE)"),
                "v-for did not iterate in array order");
        // Object-syntax :class with quoted, hyphenated key
        RequireContains(out, "class=\"is-first odd\"");
        RequireContains(out, "class=\"odd\"");
        // v-if and nested v-for inside a loop
        RequireContains(out, "<span>second</span>");
        RequireMissing(out, "v-if");
        RequireContains(out, "<b>1a</b><b>1b</b>");
        RequireContains(out, "<b>2c</b>");
        RequireMissing(out, "{{");
    }

    void VForHandlersGetLiterals()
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
        Require(sawNumber, "numeric loop field not substituted");
        Require(sawQuoted, "string loop field not quoted");
        Require(sawParen, "string with ')' not quoted");
        Require(untouched, "substitution touched other identifiers or string literals");
    }

    void AttributeBindingsAndVoidElements()
    {
        auto state = MakeState(kState);
        std::string out = Render("<input :value=\"data.big\" :disabled=\"data.flag\" :title=\"data.empty\">"
                                 "<hr><img src=\"x.png\" alt=\"{{ data.title }}\">",
                                 *state);
        RequireContains(out, "value=\"12345678901\"");
        RequireMissing(out, "disabled");
        RequireMissing(out, "title=");
        RequireMissing(out, "</hr>");
        RequireMissing(out, "</input>");
        RequireContains(out, "alt=\"A &lt;b&gt;bold&lt;/b&gt; &amp; &quot;quoted&quot; title\"");
    }

    void BrokenExpressionsDoNotThrow()
    {
        auto state = MakeState(kState);
        std::string out = Render("<p>{{ data.items[ }}</p><p v-for=\"x in data.missing\">{{ x }}</p>"
                                 "<p v-for=\"bad syntax\"></p><p>ok</p>",
                                 *state);
        RequireContains(out, "<p></p>");
        RequireContains(out, "<p>ok</p>");
    }

    void ScopesUnwind()
    {
        auto state = MakeState(kState);
        Render("<p v-for=\"item in data.items\">{{ item.id }}</p>", *state);
        // After evaluation, "item" must no longer resolve (scope popped).
        Require(state->EvaluateAsString("item") == "", "v-for scope leaked after evaluation");
        Require(state->EvaluateAsString("data.prefix") == "#", "state lookup broken after scopes");
    }

    void DispatchParsesNestedParentheses()
    {
        auto state = MakeState(kState);
        std::string received;
        state->GetValue("methods").as<sol::table>()["pick"] = [&](sol::table, std::string value) { received = value; };
        ReactiveUI &ui = ReactiveUI::GetInstance();
        ui.BindLuaState(state);
        ui.DispatchEvent("click", " pick(\"three)\") ", {});
        ui.UnbindLuaState();
        Require(received == "three)", "handler received '" + received + "'");
    }
}

int main()
{
    imhotep::Logger::GetInstance().Initialize("logs/ui-template-tests.log");
    auto &lua = ScriptManager::GetInstance().GetLuaState();
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table);

    std::cout << "--- UI templates ---\n";
    Run("EscapesInterpolationAndEntities", EscapesInterpolationAndEntities);
    Run("VHtmlIsRaw", VHtmlIsRaw);
    Run("VForScopesEveryDirective", VForScopesEveryDirective);
    Run("VForHandlersGetLiterals", VForHandlersGetLiterals);
    Run("AttributeBindingsAndVoidElements", AttributeBindingsAndVoidElements);
    Run("BrokenExpressionsDoNotThrow", BrokenExpressionsDoNotThrow);
    Run("ScopesUnwind", ScopesUnwind);
    Run("DispatchParsesNestedParentheses", DispatchParsesNestedParentheses);

    std::cout << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
