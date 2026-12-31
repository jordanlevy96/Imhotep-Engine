/** @file ElementStyleTests.cpp From an element of a page to its code, and values written back into it. No window. */
#include "editor/ElementHandles.h"
#include "editor/ElementStyle.h"

#include <doctest/doctest.h>

#include <iterator>

namespace
{
    /// A page with one element that matters, and the rules it follows, strongest last unless they say otherwise
    struct Page
    {
        PageCode code;
        PageElements page;
        std::string error;

        Page(const std::string &html, const std::string &css, const std::string &tag = "<div") : code(PageCode::Read(html, css))
        {
            page.size = {1000.0f, 500.0f};
            PageElement element;
            element.source = html.find(tag);
            element.box = {{100.0f, 100.0f}, {200.0f, 60.0f}};
            for (size_t i = 0; i < code.rules.size(); ++i)
            {
                element.rules.emplace_back(i, code.rules[i].selector[0] == '#' ? 65536u : code.rules[i].selector[0] == '.' ? 256u : 1u);
            }
            page.elements.push_back(element);
        }

        PageElement &Element() { return page.elements[0]; }
        ElementStyle Style(bool onlyThis = false) const { return {code, page, 0, onlyThis}; }

        /// The CSS after a change, or the HTML if that changed
        std::string Set(const ElementStyle::Values &values, bool onlyThis = false)
        {
            error.clear();
            const auto edit = Style(onlyThis).Set(values, error);
            if (!edit)
            {
                return "";
            }
            CHECK((edit->code.html == code.html || edit->code.css == code.css));
            return edit->code.html != code.html ? edit->code.html : edit->code.css;
        }
    };

    std::string Rule(const std::string &inside) { return ".a {\n    " + inside + "\n}\n"; }
}

TEST_CASE("A value changes where it is set, and the rest of the code stays")
{
    Page page(R"(<div class="a">x</div>)", "div { width: 1px; }\n" + Rule("width: 100px; /* wide */"));
    CHECK(page.Set({{"width", "140"}}) == "div { width: 1px; }\n" + Rule("width: 140px; /* wide */"));
    CHECK(page.Set({{"height", "20"}}) == "div { width: 1px; }\n" + Rule("width: 100px; /* wide */\n    height: 20px;"));
    CHECK(page.Set({{"width", std::nullopt}}) == "div { width: 1px; }\n.a {\n    /* wide */\n}\n");
    CHECK(page.Style().Measure("width") == 100.0);
}

TEST_CASE("The strongest declaration is the one that changes")
{
    Page id(R"(<div id="b" class="a">x</div>)", "#b { width: 1px; }\n.a { width: 2px; }\n");
    CHECK(id.Set({{"width", "9"}}) == "#b { width: 9px; }\n.a { width: 2px; }\n");
    Page later(R"(<div class="a b">x</div>)", ".a { width: 1px; }\n.b { width: 2px; width: 3px; }\n");
    CHECK(later.Set({{"width", "9"}}) == ".a { width: 1px; }\n.b { width: 2px; width: 9px; }\n");
    Page important(R"(<div class="a b">x</div>)", ".a { width: 1px !important; }\n.b { width: 2px; }\n");
    CHECK(important.Set({{"width", "9"}}) == ".a { width: 9px !important; }\n.b { width: 2px; }\n");
    Page attribute(R"(<div class="a" style="width: 5px">x</div>)", Rule("width: 1px;"));
    CHECK(attribute.Set({{"width", "9"}}) == R"(<div class="a" style="width: 9px">x</div>)");
}

TEST_CASE("Shorthands keep their other sides, and stay as short as they can")
{
    Page page(R"(<div class="a">x</div>)", Rule("padding: 18px 60px;"));
    CHECK(page.Set({{"padding-left", "75"}}) == Rule("padding: 18px 60px 18px 75px;"));
    CHECK(page.Set({{"padding-left", "75"}, {"padding-right", "75"}}) == Rule("padding: 18px 75px;"));
    CHECK(page.Set({{"padding-top", "60"}, {"padding-bottom", "60"}}) == Rule("padding: 60px;"));
    CHECK(page.Style().Measure("padding-right") == 60.0);
    Page longhand(R"(<div class="a">x</div>)", Rule("padding: 1px; padding-left: 2px;"));
    CHECK(longhand.Set({{"padding-left", "9"}}) == Rule("padding: 1px; padding-left: 9px;"));
    Page none(R"(<div class="a">x</div>)", Rule("top: 0;"));
    CHECK(none.Set({{"margin-bottom", "9"}}) == Rule("top: 0;\n    margin-bottom: 9px;"));
    CHECK_MESSAGE(none.Set({{"padding-left", "9"}, {"padding-right", "9"}}) == Rule("top: 0;\n    padding: 0 9px;"), "two at once are one line");
}

TEST_CASE("Borders keep their style and color")
{
    CHECK(Page(R"(<div class="a">x</div>)", Rule("border: 3px solid rgba(0, 1, 2, 0.5);")).Set({{"border-width", "5"}}) ==
          Rule("border: 5px solid rgba(0, 1, 2, 0.5);"));
    CHECK(Page(R"(<div class="a">x</div>)", Rule("border-left: 3px solid red;")).Set({{"border-width", "5"}}) == Rule("border-left: 5px solid red;"));
    CHECK(Page(R"(<div class="a">x</div>)", Rule("top: 0;")).Set({{"border-width", "5"}}) == Rule("top: 0;\n    border: 5px solid;"));
}

TEST_CASE("A color changes alone, wherever it is written")
{
    const auto set = [](const std::string &rule, const std::string &key, const std::string &color)
    { return Page(R"(<div class="a">x</div>)", Rule(rule)).Set({{key, color}}); };
    CHECK(set("color: red;", "color", "#00ff00") == Rule("color: #00ff00;"));
    CHECK(set("top: 0;", "color", "#00ff00") == Rule("top: 0;\n    color: #00ff00;"));
    CHECK(set("background: rgba(0, 1, 2, 0.5);", "background-color", "#00ff00") == Rule("background: #00ff00;"));
    CHECK(set("background-color: red;", "background-color", "#00ff00") == Rule("background-color: #00ff00;"));
    CHECK(set("border: 3px solid rgba(0, 1, 2, 0.5);", "border-color", "#00ff00") == Rule("border: 3px solid #00ff00;"));
    CHECK(set("border: 3px solid;", "border-color", "#00ff00") == Rule("border: 3px solid #00ff00;"));
    CHECK_MESSAGE(set("top: 0;", "border-color", "#00ff00") == Rule("top: 0;\n    border: 1px solid #00ff00;"), "without a line there is no color to see");

    Page gradient(R"(<div class="a">x</div>)", Rule("background: linear-gradient(red, blue);"));
    CHECK(gradient.Set({{"background-color", "#00ff00"}}).empty());
    CHECK(gradient.error.find("gradient") != std::string::npos);
}

TEST_CASE("A length keeps its unit where the page draws it")
{
    Page page(R"(<div class="a">x</div>)", Rule("width: 20%; padding: 1em;"));
    CHECK_MESSAGE(page.Set({{"width", "300"}}) == Rule("width: 30%; padding: 1em;"), "it was 200 wide");
    CHECK_MESSAGE(page.Set({{"padding-top", "8"}}) == Rule("width: 20%; padding: 8px 1em 1em;"), "the engine draws em padding as nothing");
}

TEST_CASE("An element without a rule of its own gets a style attribute")
{
    Page bare("<p>\n  <div @click=\"go\">x</div>\n  <div>y</div>\n</p>", "div { color: red; }\n");
    CHECK_MESSAGE(bare.Style().GetOwnRule() == ElementStyle::Attribute, "a rule for every div is not its own");
    CHECK(bare.Set({{"width", "9"}}) == "<p>\n  <div @click=\"go\" style=\"width: 9px\">x</div>\n  <div>y</div>\n</p>");
    CHECK(Page("<div>x</div>", "div { color: red; }\n").Set({{"width", "9"}}) == "div { color: red; width: 9px; }\n");
}

TEST_CASE("Only this one: everything goes to its style attribute")
{
    Page page(R"(<div class="a">x</div>)", Rule("padding: 18px 60px; width: 1px !important;"));
    CHECK(page.Set({{"padding-left", "75"}}, true) == R"(<div class="a" style="padding-left: 75px">x</div>)");
    CHECK(page.Set({{"width", "9"}}, true) == R"(<div class="a" style="width: 9px !important">x</div>)");
    Page again(R"(<div class="a" style="padding: 1px; color: red">x</div>)", Rule("padding: 18px 60px;"));
    CHECK(again.Set({{"padding-left", "75"}}, true) == R"(<div class="a" style="padding: 1px 1px 1px 75px; color: red">x</div>)");
    CHECK(again.Set({{"width", "9"}}, true) == R"(<div class="a" style="padding: 1px; color: red; width: 9px">x</div>)");
}

TEST_CASE("What the page's values set can't be written over")
{
    Page page(R"(<div style="width: {{ data.w }}px">x</div>)", "b { top: 0; }\n");
    page.Element().rules.clear();
    CHECK(page.Set({{"width", "9"}}).empty());
    CHECK(page.error.find("data.w") != std::string::npos);
    CHECK(page.Set({{"height", "9"}}) == R"(<div style="width: {{ data.w }}px; height: 9px">x</div>)");
}

TEST_CASE("Rules in the page count where they stand, and places in the template lead back to the HTML")
{
    const std::string html = "<head>\r\n<style>.a { width: 1px; }</style>\r\n<!-- CSS_PLACEHOLDER -->\r\n<style>.a { width: 3px; }</style></head>\r\n<div class=\"a\">x</div>";
    std::string plain = html;
    plain.erase(std::remove(plain.begin(), plain.end(), '\r'), plain.end());
    const PageCode code = PageCode::Read(plain, ".a { width: 2px; }");
    REQUIRE(code.rules.size() == 3);
    CHECK(code.rules[0].inHtml);
    CHECK_FALSE(code.rules[1].inHtml);
    CHECK(code.rules[2].declarations.at(0).value == "3px");

    std::string page = html;
    const std::string mark = "<!-- CSS_PLACEHOLDER -->";
    page.replace(page.find(mark), mark.size(), "<style>\n.a { width: 2px; }    </style>");
    CHECK(code.FromTemplate(page, page.find("<div")) == plain.find("<div"));
    CHECK(code.FromTemplate(page, page.find("<style")) == plain.find("<style"));

    Page second(plain, ".a { width: 2px; }");
    CHECK(second.Set({{"width", "9"}}).find("width: 9px; }</style></head>") != std::string::npos);
}

TEST_CASE("A place in the code is found again after a change before it")
{
    const std::string before = "<a></a>\n<b></b>\n";
    CHECK(PageCode::Follow(before, "<a>12</a>\n<b></b>\n", before.find("<b>")) == before.find("<b>") + 2);
    CHECK_MESSAGE(PageCode::Follow(before, "<a></a>\n<i></i>\n<b></b>\n", before.find("<b>")) == before.find("<b>") + 8, "also behind another tag");
    CHECK(PageCode::Follow(before, "\n<b></b>\n", before.find("<b>")) == 1);
    CHECK(PageCode::Follow(before, "<a></a>\n<b>1</b>\n", before.find("<b>")) == before.find("<b>"));
}

TEST_CASE("How many places use a rule is counted in the HTML, also where they don't show")
{
    const auto code = PageCode::Read(R"(<b class="x y"></b><i v-if="no" class="x"></i><i class="z" id="q"></i>)", "");
    CHECK(code.CountUsers(".x") == 2);
    CHECK(code.CountUsers("div .x.y") == 1);
    CHECK(code.CountUsers("i") == 2);
    CHECK(code.CountUsers("b, #q") == 2);
}

TEST_CASE("Dragging an edge changes the room around the words, or the size where the code sets one")
{
    Page page(R"(<div class="a">x</div>)", Rule("padding: 10px 50px;"));
    page.Element().padding = {10.0f, 50.0f, 10.0f, 50.0f};
    const ElementHandle right{ElementHandle::Kind::Size, {1, 0}};
    ElementDrag drag(right, page.Element(), page.Style(), false, false);
    CHECK(page.Set(drag.To({20.0f, 3.0f})) == Rule("padding: 10px 70px;"));
    CHECK(drag.Describe() == "Padding 70px left and right");
    CHECK_MESSAGE(drag.To({20.0f, 9.0f}).empty(), "the same value again is no change");

    // In the middle of a menu both sides move, so the edge went half as far as the box grew: 20 for 20 on each side.
    PageElement drawn = page.Element();
    drawn.padding.left = drawn.padding.right = 70.0f;
    drawn.box = {{100.0f, 100.0f}, {240.0f, 60.0f}}; // From the left instead: 40
    drag.Learn(drawn);
    CHECK_MESSAGE(page.Set(drag.To({20.0f, 0.0f})) == Rule("padding: 10px 60px;"), "so that the edge is where the mouse is");

    ElementDrag wide(right, page.Element(), page.Style(), false, true);
    CHECK(page.Set(wide.To({20.0f, 0.0f})) == Rule("padding: 10px 50px;\n    width: 120px;"));
    Page fixed(R"(<div class="a">x</div>)", Rule("width: 200px;"));
    ElementDrag size(right, fixed.Element(), fixed.Style(), false, false);
    CHECK(fixed.Set(size.To({-50.0f, 0.0f})) == Rule("width: 150px;"));
    CHECK(fixed.Set(size.To({-500.0f, 0.0f})) == Rule("width: 0px;"));
}

TEST_CASE("Padding and margin have handles of their own, and the element itself moves")
{
    Page page(R"(<div class="a">x</div>)", Rule("padding: 10px 50px; margin: 5px;"));
    page.Element().padding = {10.0f, 50.0f, 10.0f, 50.0f};
    page.Element().margin = {5.0f, 5.0f, 5.0f, 5.0f};
    const auto drag = [&](ElementHandle::Kind kind, const glm::ivec2 &way, bool single, const glm::vec2 &by)
    {
        return page.Set(ElementDrag({kind, way}, page.Element(), page.Style(), single, false).To(by));
    };
    using Kind = ElementHandle::Kind;
    CHECK(drag(Kind::Padding, {-1, 0}, false, {8.0f, 0.0f}) == Rule("padding: 10px 58px; margin: 5px;"));
    CHECK(drag(Kind::Padding, {-1, 0}, true, {8.0f, 0.0f}) == Rule("padding: 10px 50px 10px 58px; margin: 5px;"));
    CHECK(drag(Kind::Margin, {0, 1}, false, {0.0f, 8.0f}) == Rule("padding: 10px 50px; margin: 5px 5px 13px;"));
    CHECK(drag(Kind::Margin, {0, -1}, false, {0.0f, -8.0f}) == Rule("padding: 10px 50px; margin: 13px 5px 5px;"));
    CHECK_MESSAGE(drag(Kind::Body, {0, 0}, false, {4.0f, 30.0f}) == Rule("padding: 10px 50px; margin: 35px 5px 5px;"), "one direction at a time");
    CHECK_MESSAGE(drag(Kind::Body, {0, 0}, false, {-4.0f, -30.0f}) == Rule("padding: 10px 50px; margin: -25px 5px 5px;"), "up, over what is there");

    Page placed(R"(<div class="a">x</div>)", Rule("position: absolute; top: 10px; right: 20px;"));
    placed.Element().isPlaced = true;
    CHECK(placed.Set(ElementDrag({Kind::Body, {0, 0}}, placed.Element(), placed.Style(), false, false).To({-5.0f, 7.0f})) ==
          Rule("position: absolute; top: 17px; right: 25px;"));
}

TEST_CASE("Handles are found under the mouse, and the box itself between them")
{
    PageElement element;
    element.box = {{100.0f, 100.0f}, {200.0f, 60.0f}};
    element.padding = {15.0f, 40.0f, 15.0f, 40.0f};
    const auto at = [&](float x, float y) { return ElementHandle::FindAt(element, 0.5f, {x, y}); };
    CHECK(*at(151.0f, 64.0f) == ElementHandle{ElementHandle::Kind::Size, {1, 0}});
    CHECK(*at(149.0f, 81.0f) == ElementHandle{ElementHandle::Kind::Size, {1, 1}});
    CHECK(at(100.0f, 65.0f)->kind == ElementHandle::Kind::Body);
    CHECK_FALSE(at(10.0f, 10.0f));
}
