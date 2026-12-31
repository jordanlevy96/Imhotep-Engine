/** @file ColorTextTests.cpp Colors in CSS, and what a color picker makes of them. No window. */
#include "editor/ColorText.h"

#include <doctest/doctest.h>

TEST_CASE("Colors are read, and written the way they were")
{
    for (const char *text : {"#00ff00", "#12AB34", "rgb(1, 2, 3)", "rgba(1, 2, 3, 0.35)", "rgba(1,2,3,0.35)", "rgba(9, 8, 7, 1)", "rgba(0, 0, 0, 0)"})
    {
        CAPTURE(text);
        REQUIRE(ColorText::Read(text));
        CHECK(ColorText::Write(*ColorText::Read(text), text) == text);
    }
    CHECK(ColorText::Write(*ColorText::Read("#0f0")) == "#00ff00");
    CHECK(ColorText::Write(*ColorText::Read("#00ff0080")) == "rgba(0, 255, 0, 0.5)");
    CHECK_MESSAGE(ColorText::Write({0.0f, 1.0f, 0.0f, 0.5f}, "#00ff00") == "rgba(0, 255, 0, 0.5)", "a hex color can't be see-through here");
    for (const char *text : {"", "red", "#12", "#ggg", "rgb(1, 2)", "rgb(var(--a))", "rgba(1, 2, 3, 4, 5)", "url(#fff)"})
    {
        CAPTURE(text);
        CHECK_FALSE(ColorText::Read(text));
    }
}

TEST_CASE("A color is told from the rest of a value")
{
    for (const char *part : {"#fff", "red", "transparent", "rgba(0, 0, 0, 0.5)", "hsl(1, 2%, 3%)"}) CHECK(ColorText::IsColor(part));
    for (const char *part : {"solid", "3px", "none", "url(a.png)", "linear-gradient(red, blue)", "no-repeat", "0"}) CHECK_FALSE(ColorText::IsColor(part));
}

TEST_CASE("Hue, color and brightness go there and back")
{
    for (const char *text : {"#ff0000", "#00ffff", "#ff00ff", "#123456", "#808080", "#000000", "#ffffff", "#fe0102"})
    {
        CAPTURE(text);
        CHECK(ColorText::Write(ColorText::FromHue(ColorText::ToHue(*ColorText::Read(text)))) == text);
    }
    CHECK(ColorText::ToHue(*ColorText::Read("#00ff00")).x == doctest::Approx(1.0f / 3.0f));
}

TEST_CASE("A style sheet's colors are listed once, the usual ones first")
{
    const std::string css = "#go { color: #0f0; background: rgba(1, 2, 3, 0.5); } .red { border: 1px solid #00ff00; top: 1px }";
    CHECK(ColorText::List(css, 9) == std::vector<std::string>{"#0f0", "rgba(1, 2, 3, 0.5)"});
    CHECK(ColorText::List(css, 1).size() == 1);
}
