/** @file StyleTextTests.cpp Reading CSS with its places, and changing one part of it. No window. */
#include "editor/StyleText.h"

#include <doctest/doctest.h>

namespace
{
    const std::string kSheet = R"(/* .no { width: 1px } */
body { margin: 0; color: red }
.start-button, a:hover > .big {
    padding: 18px 60px;   /* room { ; } */
    background: rgba(0, 255, 255, 0.06) !important;
    font-family: "a;b}"
}
@font-face { font-family: x; }
@media (max-width: 600px) { .big { WIDTH : 50% ; } }
.empty {}
)";

    StyleRule Rule(const std::vector<StyleRule> &rules, const std::string &selector)
    {
        for (const auto &rule : rules)
        {
            if (rule.selector == selector)
            {
                return rule;
            }
        }
        FAIL("no rule ", selector);
        return {};
    }
}

TEST_CASE("Rules and declarations are found with their places")
{
    const auto rules = StyleText::ReadRules(kSheet);
    REQUIRE(rules.size() == 4);
    CHECK(rules[0].selector == "body");
    REQUIRE(rules[0].declarations.size() == 2);
    CHECK(rules[0].declarations[1].value == "red");

    const auto button = Rule(rules, ".start-button, a:hover > .big");
    CHECK(kSheet[button.end] == '}');
    REQUIRE(button.declarations.size() == 3);
    CHECK(button.declarations[0].value == "18px 60px");
    CHECK(button.declarations[1].value == "rgba(0, 255, 255, 0.06)");
    CHECK(button.declarations[1].important);
    CHECK(button.declarations[2].value == "\"a;b}\"");

    CHECK(rules[2].media == " (max-width: 600px)");
    CHECK(rules[2].declarations.at(0).name == "width");
    CHECK(rules[2].declarations.at(0).value == "50%");
    CHECK(rules[3].declarations.empty());
}

TEST_CASE("A value changes in its place, and everything else stays")
{
    const auto rules = StyleText::ReadRules(kSheet);
    const auto button = Rule(rules, ".start-button, a:hover > .big");
    const auto swap = [](std::string text, const std::string &from, const std::string &to)
    {
        return text.replace(text.find(from), from.size(), to);
    };
    CHECK(StyleText::Change(kSheet, button.declarations[0], "18px 75px") == swap(kSheet, "18px 60px", "18px 75px"));
    CHECK(StyleText::Change(kSheet, button.declarations[1], "#fff") == swap(kSheet, "rgba(0, 255, 255, 0.06)", "#fff"));
    CHECK(StyleText::Change(kSheet, rules[2].declarations[0], "40%") == swap(kSheet, "50%", "40%"));
}

TEST_CASE("A new declaration is laid out like those before it")
{
    const auto add = [](const std::string &css)
    {
        return StyleText::Add(css, StyleText::ReadRules(css).at(0), "width", "10px");
    };
    CHECK(add(".a {\n    top: 1px;\n}\n") == ".a {\n    top: 1px;\n    width: 10px;\n}\n");
    CHECK(add("  .a {\n  \ttop: 1px\n  }") == "  .a {\n  \ttop: 1px;\n  \twidth: 10px;\n  }");
    CHECK(add(".a {\n    top: 1px; /* why */\n}") == ".a {\n    top: 1px; /* why */\n    width: 10px;\n}");
    CHECK(add(".a { top: 1px; }") == ".a { top: 1px; width: 10px; }");
    CHECK(add(".a{top:1px}") == ".a{top:1px; width: 10px;}");
    CHECK(add(".a{top:1px !important}") == ".a{top:1px !important; width: 10px;}");
    CHECK(add(".a { top: 1px /* why */ }") == ".a { top: 1px; width: 10px; /* why */ }");
    CHECK(add(".a {}") == ".a {\n    width: 10px;\n}");
    CHECK(add("    .a {\n    }") == "    .a {\n        width: 10px;\n    }");
    CHECK(add(".a {\n    /* later */\n}") == ".a {\n    /* later */\n    width: 10px;\n}");
}

TEST_CASE("A style attribute can get, change and lose a declaration")
{
    const std::string html = R"(<b style="color: red" id="x">)";
    const size_t from = html.find("color"), to = html.find("\" id");
    const auto style = StyleText::ReadAttribute(html, from, to);
    REQUIRE(style.declarations.size() == 1);
    CHECK(StyleText::Add(html, style, "top", "2px") == R"(<b style="color: red; top: 2px" id="x">)");
    CHECK(StyleText::Remove(html, style.declarations[0]) == R"(<b style="" id="x">)");
    const std::string empty = R"(<b style="">)";
    CHECK(StyleText::Add(empty, StyleText::ReadAttribute(empty, 10, 10), "top", "2px") == R"(<b style="top: 2px">)");
}

TEST_CASE("A removed declaration takes its line along")
{
    const auto remove = [](const std::string &css, size_t which)
    {
        return StyleText::Remove(css, StyleText::ReadRules(css).at(0).declarations.at(which));
    };
    CHECK(remove(".a {\n    top: 1px;\n    left: 2px;\n}", 0) == ".a {\n    left: 2px;\n}");
    CHECK(remove(".a { top: 1px; left: 2px; }", 0) == ".a { left: 2px; }");
    CHECK(remove(".a { top: 1px; left: 2px; }", 1) == ".a { top: 1px; }");
    CHECK(remove(".a {\n    top: 1px; /* why */\n}", 0) == ".a {\n    /* why */\n}");
}

TEST_CASE("Values, selectors and lengths come apart")
{
    using Parts = std::vector<std::string>;
    CHECK(StyleText::Split(" 3px solid rgba(0, 1, 2, 0.5) ") == Parts{"3px", "solid", "rgba(0, 1, 2, 0.5)"});
    CHECK(StyleText::Split("").empty());
    CHECK(StyleText::SplitSelectors(".a, .b:not(.c, .d)") == Parts{".a", ".b:not(.c, .d)"});
    CHECK(StyleText::NamesOfTarget(".menu > div.button#go:hover") == Parts{"div", ".button", "#go"});
    CHECK(StyleText::NamesOfTarget("*").empty());

    CHECK(StyleLength::Read("-1.5em")->number == doctest::Approx(-1.5));
    CHECK(StyleLength::Read("50%")->unit == "%");
    CHECK(StyleLength::Read("0")->unit.empty());
    for (const char *other : {"", "auto", "inf", "solid", "#123", "rgb(1, 2, 3)", "-"})
    {
        CAPTURE(other);
        CHECK_FALSE(StyleLength::Read(other));
    }
    CHECK(StyleLength::Write(12.0) == "12px");
    CHECK(StyleLength::Write(33.333, "%") == "33.33%");
    CHECK(StyleLength::Write(-0.001) == "0px");
}
