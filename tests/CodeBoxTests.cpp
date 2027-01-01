/** @file CodeBoxTests.cpp Editing code with the keyboard and the mouse. No window. */
#include "editor/CodeBox.h"
#include "util/InputEvent.h"

#include <doctest/doctest.h>

namespace
{
    struct Box
    {
        CodeBox box;
        std::string copied;
        CodeBox::Clipboard clipboard{[this] { return copied; }, [this](const std::string &text) { copied = text; }};

        explicit Box(const std::string &text = "") : box(text, ColorShaderCode) { box.SetSize(5, 40); }

        /// Presses keys, separated by spaces, with the same modifiers.
        Box &Keys(const std::string &keys, int mods = 0)
        {
            for (size_t from = 0; from < keys.size();)
            {
                const size_t to = std::min(keys.find(' ', from), keys.size());
                CHECK(box.Key(keys.substr(from, to - from), mods, clipboard));
                from = to + 1;
            }
            return *this;
        }

        /// One letter at a time, as from a keyboard
        Box &Type(const std::string &text)
        {
            for (const char c : text)
            {
                c == '\n' ? static_cast<void>(Keys("ENTER")) : box.Insert(std::string(1, c));
            }
            return *this;
        }

        const std::string &Text() const { return box.GetText(); }
        std::string Html(const std::map<int, std::string> &marks = {}) { return box.ToHtml(marks, true, 8.0f, 20); }
    };

    int Count(const std::string &text, const std::string &what)
    {
        int count = 0;
        for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++count;
        return count;
    }
}

TEST_CASE("Typing, new lines and erasing")
{
    Box code;
    code.Type("if (on)\n{\nx = 1.0;\n}");
    CHECK_MESSAGE(code.Text() == "if (on)\n{\n    x = 1.0;\n}", "the inside is indented, and the end comes back out");
    code.Keys("UP END BACKSPACE BACKSPACE");
    CHECK(code.Text() == "if (on)\n{\n    x = 1.\n}");
    code.Keys("HOME BACKSPACE"); // From the first letter of the line: one step of the indent.
    CHECK(code.Text() == "if (on)\n{\nx = 1.\n}");
    code.Keys("BACKSPACE DELETE");
    CHECK(code.Text() == "if (on)\n{ = 1.\n}");
}

TEST_CASE("The cursor moves by letters, words, lines and pages, and comes back to its column")
{
    Box code("float wide = 0.5;\nint a;\nfloat other = 1.0;\n4\n5\n6\n7");
    code.Keys("END DOWN DOWN");
    code.Type("|");
    CHECK(code.box.GetLine(3) == "float other = 1.0|;");
    code.Keys("BACKSPACE");
    code.Keys("LEFT", InputMods::Alt).Type("|");
    CHECK(code.box.GetLine(3) == "float other = 1.|0;");
    code.Keys("BACKSPACE").Keys("RIGHT", InputMods::Super).Type("|");
    CHECK(code.box.GetLine(3) == "float other = 1.0;|");
    code.Keys("BACKSPACE").Keys("DOWN", InputMods::Super);
    CHECK(code.box.GetCursorLine() == 7);
    CHECK_MESSAGE(code.box.GetFirstLine() == 3, "the last five lines show");
    code.Keys("PAGE_UP");
    CHECK(code.box.GetCursorLine() == 3);
    code.Keys("HOME", InputMods::Control);
    CHECK(code.box.GetCursorLine() == 1);
    CHECK(code.box.GetFirstLine() == 1);
}

TEST_CASE("Selecting, copying and pasting")
{
    Box code("one two\nthree");
    code.Keys("RIGHT RIGHT RIGHT", InputMods::Shift);
    CHECK(code.box.GetSelected() == "one");
    code.Keys("X", InputMods::Super);
    CHECK(code.Text() == " two\nthree");
    code.Keys("END").Keys("V", InputMods::Control);
    CHECK(code.Text() == " twoone\nthree");
    code.Keys("A", InputMods::Super);
    CHECK(code.box.GetSelected() == code.Text());
    code.Type("x");
    CHECK(code.Text() == "x");
    code.copied = "a\r\nb\tc";
    code.Keys("V", InputMods::Super);
    CHECK_MESSAGE(code.Text() == "xa\nb\tc", "without the carriage return of Windows");
}

TEST_CASE("Undo takes back words and whole steps, and redo brings them again")
{
    Box code;
    code.Type("vec3 color");
    code.Keys("Z", InputMods::Super);
    CHECK(code.Text() == "vec3");
    code.Keys("Z", InputMods::Super);
    CHECK(code.Text().empty());
    code.Keys("Y", InputMods::Control).Keys("Z", InputMods::Super | InputMods::Shift);
    CHECK(code.Text() == "vec3 color");
    code.Keys("BACKSPACE BACKSPACE BACKSPACE").Keys("Z", InputMods::Super);
    CHECK(code.Text() == "vec3 color");
    code.box.Replace("from outside");
    CHECK(code.Text() == "from outside");
    code.Keys("Z", InputMods::Super);
    CHECK(code.Text() == "vec3 color");
    code.Type("!");
    code.Keys("Y", InputMods::Super);
    CHECK_MESSAGE(code.Text() == "vec3 color!", "after typing there is nothing to bring again");
}

TEST_CASE("Tab indents, and lines can be switched off")
{
    Box code("a;\nb;\n\nc;");
    code.Keys("DOWN DOWN DOWN", InputMods::Shift); // Up to the start of c.
    code.Keys("TAB");
    CHECK(code.Text() == "    a;\n    b;\n\nc;");
    code.Keys("SLASH", InputMods::Super);
    CHECK(code.Text() == "    // a;\n    // b;\n\nc;");
    code.Keys("SLASH", InputMods::Super);
    code.Keys("TAB", InputMods::Shift);
    CHECK(code.Text() == "a;\nb;\n\nc;");
    code.Keys("DOWN", InputMods::Super).Keys("SLASH", InputMods::Super).Type("|");
    CHECK_MESSAGE(code.box.GetLine(4) == "// c;|", "the cursor stays where it is in the line");
    code.Keys("HOME HOME TAB TAB");
    CHECK(code.box.GetLine(4) == "        // c;|");
}

TEST_CASE("The mouse sets the cursor, selects and scrolls")
{
    Box code("first\nsecond line\nthird\n4\n5\n6\n7\n8");
    code.box.Press(1, 6, false);
    code.box.Drag(2, 2);
    CHECK(code.box.GetSelected() == " line\nth");
    code.box.Press(1, 2, false);
    code.box.SelectWord();
    CHECK(code.box.GetSelected() == "second");
    code.box.Press(0, 100, false);
    code.Type("!");
    CHECK(code.box.GetLine(1) == "first!");
    code.box.Drag(5, 0);
    code.box.Drag(5, 0);
    CHECK(code.box.GetFirstLine() == 3);
    CHECK(code.box.GetCursorLine() == 7);
    code.box.Scroll(100);
    CHECK(code.box.GetFirstLine() == 8);
    code.box.Scroll(-100);
    CHECK(code.box.GetFirstLine() == 1);
    code.box.Press(3, -4, true); // On the line numbers
    CHECK(code.box.GetCursorLine() == 4);
    code.box.GoTo(8);
    CHECK(code.box.GetCursorLine() == 8);
}

TEST_CASE("A long line scrolls sideways with the cursor and comes back")
{
    Box code(std::string(100, 'a') + "z\nb");
    CHECK(Count(code.Html(), "z<") == 0);
    code.Keys("END");
    CHECK(code.Html().find("aaaz") != std::string::npos);
    code.Keys("HOME");
    CHECK(Count(code.Html(), "z<") == 0);
    code.box.Scroll(0, 1000);
    CHECK(code.Html().find("aaaz") != std::string::npos);
}

TEST_CASE("The page gets rows with numbers, colors, the cursor, the selection and mistakes")
{
    Box code("// a < b\n#version 330\nfloat x = sin(1.5);\nif (x)\n5\n6");
    code.box.SetSize(5, 60);
    const std::string html = code.Html({{3, "no such thing & more"}});
    CHECK(Count(html, "class=\"code-row") == 5);
    CHECK(html.find("<span class=\"code-c\">// a &lt; b</span>") != std::string::npos);
    CHECK(html.find("<span class=\"code-d\">#version 330</span>") != std::string::npos);
    CHECK(html.find("<span class=\"code-t\">float</span> x = <span class=\"code-f\">sin</span>(<span class=\"code-n\">1.5</span>);") != std::string::npos);
    CHECK(html.find("<span class=\"code-k\">if</span>") != std::string::npos);
    CHECK(html.find("no such thing &amp; more") != std::string::npos);
    CHECK(html.find("code-row code-wrong") != std::string::npos);
    CHECK_MESSAGE(html.find("left: 48.00px") != std::string::npos, "six columns of line number before the text");
    CHECK(Count(code.box.ToHtml({}, false, 8.0f, 20), "code-cursor") == 0);

    Box wide("\tx \xC3\xA9 y");
    wide.Keys("END");
    CHECK_MESSAGE(wide.Html().find("left: 120.00px") != std::string::npos, "a tab is four columns and a letter one, whatever its bytes");
    CHECK(wide.Html().find("x ? y") != std::string::npos);
    wide.Keys("LEFT LEFT BACKSPACE");
    CHECK(wide.Text() == "\tx  y");
}

TEST_CASE("HTML has comments with an end, two spaces for each step in, and ends that go back out")
{
    Box page("<ul>\n</ul>");
    page.box.SetHabits("<!--", "-->", 2);
    page.Keys("END ENTER");
    page.Type("<li>\nx\n</li>\n<br>\ny");
    CHECK(page.Text() == "<ul>\n  <li>\n    x\n  </li>\n  <br>\n  y\n</ul>");
    page.Keys("SLASH", InputMods::Control);
    CHECK(page.Text() == "<ul>\n  <li>\n    x\n  </li>\n  <br>\n  <!-- y -->\n</ul>");
    page.Keys("SLASH", InputMods::Control);
    CHECK(page.Text() == "<ul>\n  <li>\n    x\n  </li>\n  <br>\n  y\n</ul>");
    CHECK(page.box.CanUndo());
    CHECK_FALSE(page.box.CanRedo());
}

TEST_CASE("A number is taken hold of and turned, as one step of undo")
{
    const std::string css = ".a1 {\n    padding: 18px -5px;\n    color: #00ff00;\n    opacity: 0.95;\n}\n";
    Box code(css);
    const auto turn = [&](int row, int column, int steps)
    {
        if (!code.box.GrabNumber(row, column))
        {
            return std::string();
        }
        code.box.TurnNumber(steps / 2);
        code.box.TurnNumber(steps);
        code.box.DropNumber();
        const std::string text = code.Text();
        code.Keys("Z", InputMods::Control);
        CHECK(code.Text() == css);
        return text;
    };
    const auto with = [&](const std::string &from, const std::string &to)
    {
        std::string text = css;
        return text.replace(text.find(from), from.size(), to);
    };
    CHECK(turn(1, 14, 4) == with("18px", "22px"));
    CHECK_MESSAGE(turn(1, 17, 90) == with("18px", "108px"), "its unit is a part of it");
    CHECK_MESSAGE(turn(1, 14, -30) == with("18px", "0px"), "one without a minus stops at 0");
    CHECK(turn(1, 19, 8) == with("-5px", "3px"));
    CHECK(turn(3, 15, 7) == with("0.95", "1.02"));
    for (const auto &[row, column] : {std::pair(0, 3), {2, 14}, {2, 16}, {1, 5}, {4, 0}})
    {
        CAPTURE(row);
        CAPTURE(column);
        CHECK_MESSAGE(turn(row, column, 5).empty(), "names, colors and the rest are no numbers");
    }

    Box shader("x = a-2.50;");
    REQUIRE(shader.box.GrabNumber(0, 7));
    shader.box.TurnNumber(1);
    CHECK_MESSAGE(shader.Text() == "x = a-2.51;", "a minus between two values is not the number's");
    CHECK(shader.box.GetSelected() == "2.51");
}

TEST_CASE("Steps of several boxes in the same moment have the same time")
{
    CodeBox first("a"), second("b"), third("c");
    {
        const CodeBox::Moment together;
        first.Replace("a1");
        second.Replace("b1");
    }
    third.Replace("c1");
    CHECK(first.GetStepTime(false) == second.GetStepTime(false));
    CHECK(third.GetStepTime(false) > first.GetStepTime(false));
}

TEST_CASE("Steps of several boxes can be put in order, and one that goes on is one")
{
    CodeBox first("a"), second("b");
    CHECK(first.GetStepTime(false) == 0);
    first.Replace("a1");
    second.Replace("b1");
    CHECK(second.GetStepTime(false) > first.GetStepTime(false));
    first.Replace("a2", true);
    CHECK_MESSAGE(second.GetStepTime(false) > first.GetStepTime(false), "it belongs to the older step");
    const CodeBox::Clipboard none;
    first.Key("Z", InputMods::Control, none);
    CHECK(first.GetText() == "a");
    CHECK(first.GetStepTime(true) > 0);

    first.PointAt(1);
    CHECK(first.ToHtml({}, false, 8.0f, 20).find("code-here") != std::string::npos);
    first.Key("END", 0, none);
    CHECK(first.ToHtml({}, false, 8.0f, 20).find("code-here") == std::string::npos);
}
