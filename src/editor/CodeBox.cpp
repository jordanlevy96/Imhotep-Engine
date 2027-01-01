/** @file CodeBox.cpp Editing a text with the keyboard and the mouse, and drawing it as HTML. */
#include "editor/CodeBox.h"

#include "util/InputEvent.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace
{
    constexpr int kTab = 4;
    constexpr size_t kMostSteps = 200;

    // One clock for all boxes, so that their steps can be put in order.
    std::uint64_t clockTime = 0;
    int clockHolds = 0; ///< CodeBox::Moments that stop it

    bool IsWordPart(char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    }

    /// A byte after the first of a letter outside ASCII
    bool Continues(char c)
    {
        return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
    }

    int Width(char c)
    {
        return c == '\t' ? kTab : (Continues(c) || c == '\r') ? 0 : 1;
    }

    std::string Escape(char c)
    {
        switch (c)
        {
        case '&': return "&amp;";
        case '<': return "&lt;";
        case '>': return "&gt;";
        default: return std::string(1, static_cast<unsigned char>(c) < 128 && c >= ' ' ? c : '?');
        }
    }

    size_t Indent(const std::string &line)
    {
        const size_t text = line.find_first_not_of(" \t");
        return text == std::string::npos ? line.size() : text;
    }
}

CodeBox::CodeBox(std::string text, Colors colors) : m_colors(std::move(colors))
{
    m_now.text = std::move(text);
}

void CodeBox::SetHabits(const std::string &comment, const std::string &commentEnd, int indent)
{
    m_comment = comment;
    m_commentEnd = commentEnd;
    m_indent = std::max(indent, 1);
}

CodeBox::Moment::Moment()
{
    clockTime += clockHolds++ == 0 ? 1 : 0;
}

CodeBox::Moment::~Moment()
{
    --clockHolds;
}

void CodeBox::Keep(std::vector<State> &history, State state)
{
    clockTime += clockHolds == 0 ? 1 : 0;
    state.time = clockTime;
    history.push_back(std::move(state));
    if (history.size() > kMostSteps)
    {
        history.erase(history.begin());
    }
}

std::uint64_t CodeBox::GetStepTime(bool redo) const
{
    const auto &history = redo ? m_redo : m_undo;
    return history.empty() ? 0 : history.back().time;
}

void CodeBox::Begin(Change change)
{
    if (change == Change::Other || change != m_lastChange || m_now.cursor != m_lastPlace)
    {
        Keep(m_undo, m_now);
    }
    m_redo.clear();
    m_lastChange = change;
}

void CodeBox::Splice(size_t from, size_t to, const std::string &text)
{
    m_now.text.replace(from, to - from, text);
    m_now.cursor = m_now.anchor = m_lastPlace = from + text.size();
    m_wantedColumn = -1;
    ShowCursor();
}

void CodeBox::Replace(const std::string &text, bool goesOn)
{
    if (text == m_now.text)
    {
        return;
    }
    const int row = RowOf(m_now.cursor);
    const int column = ColumnOf(m_now.cursor);
    if (!goesOn || m_undo.empty())
    {
        Begin(Change::Other);
    }
    m_now.text = text;
    m_now.cursor = m_now.anchor = PlaceAt(row, column);
    m_firstRow = std::clamp(m_firstRow, 0, CountLines() - 1);
}

void CodeBox::Insert(const std::string &text)
{
    std::string clean;
    for (const char c : text)
    {
        if (c != '\r' && (c == '\n' || c == '\t' || static_cast<unsigned char>(c) >= ' '))
        {
            clean += c;
        }
    }
    if (clean.empty())
    {
        return;
    }
    const auto [from, to] = GetSelection();
    // A step of undo takes back a word, not a letter.
    const bool goesOn = clean.size() == 1 && clean != " " && from == to;
    Begin(goesOn ? Change::Typing : Change::Other);
    size_t start = from;
    std::string before;
    if (from == to && (clean == "}" || (clean == "/" && from > 0 && m_now.text[from - 1] == '<')))
    {
        // It belongs one level further out than the lines inside, and so does the </ of an HTML element.
        const size_t line = LineStart(from);
        const size_t end = clean == "/" ? from - 1 : from;
        if (end - line >= static_cast<size_t>(m_indent) && m_now.text.find_first_not_of(' ', line) >= end)
        {
            start = end - static_cast<size_t>(m_indent);
            before = m_now.text.substr(end, from - end);
        }
    }
    Splice(start, to, before + clean);
    m_lastChange = clean == " " ? Change::Typing : m_lastChange;
}

bool CodeBox::OpensAt(size_t at) const
{
    const std::string &text = m_now.text;
    if (at == 0 || text[at - 1] == '{')
    {
        return at > 0;
    }
    if (text[at - 1] != '>' || (at > 1 && text[at - 2] == '/'))
    {
        return false;
    }
    const size_t tag = text.rfind('<', at - 1);
    return tag != std::string::npos && std::isalpha(static_cast<unsigned char>(text[tag + 1])) &&
           text.find('>', tag) == at - 1 && text.compare(tag, 3, "<br") != 0 && text.compare(tag, 4, "<img") != 0 &&
           text.compare(tag, 6, "<input") != 0;
}

void CodeBox::NewLine()
{
    const auto [from, to] = GetSelection();
    const size_t line = LineStart(from);
    std::string indent = m_now.text.substr(line, from - line);
    indent.resize(Indent(indent));
    if (from > line && OpensAt(from))
    {
        indent += std::string(static_cast<size_t>(m_indent), ' ');
    }
    Begin(Change::Other);
    Splice(from, to, "\n" + indent);
}

void CodeBox::EraseSelected()
{
    const auto [from, to] = GetSelection();
    if (from != to)
    {
        Begin(Change::Other);
        Splice(from, to, "");
    }
}

void CodeBox::EditLines(const std::function<std::string(const std::string &line)> &edit)
{
    const auto [from, to] = GetSelection();
    const size_t start = LineStart(from);
    // A selection that ends at the start of a line leaves that line out.
    const size_t end = LineEnd(to > from && LineStart(to) == to ? to - 1 : to);
    std::string changed;
    for (size_t line = start; line <= end;)
    {
        const size_t lineEnd = LineEnd(line);
        changed += edit(m_now.text.substr(line, lineEnd - line)) + (lineEnd < end ? "\n" : "");
        line = lineEnd + 1;
    }
    if (changed == m_now.text.substr(start, end - start))
    {
        return;
    }
    const bool selected = from != to;
    const size_t size = m_now.text.size();
    Begin(Change::Other);
    Splice(start, end, changed);
    if (selected)
    {
        m_now.anchor = start;
    }
    else
    {
        const auto moved = static_cast<long>(m_now.text.size()) - static_cast<long>(size);
        m_now.cursor = m_now.anchor = static_cast<size_t>(std::max(static_cast<long>(start), static_cast<long>(from) + moved));
    }
    m_lastPlace = m_now.cursor;
}

void CodeBox::ToggleComment()
{
    const auto [from, to] = GetSelection();
    const std::string lines = m_now.text.substr(LineStart(from), LineEnd(to) - LineStart(from));
    const auto isComment = [this](const std::string &line)
    {
        return line.compare(Indent(line), m_comment.size(), m_comment) == 0;
    };
    const bool commented = isComment(lines);
    EditLines([&](std::string line)
    {
        const size_t indent = Indent(line);
        if (indent == line.size())
        {
            return line;
        }
        if (!commented)
        {
            return line.insert(indent, m_comment + " ") + (m_commentEnd.empty() ? "" : " " + m_commentEnd);
        }
        if (!isComment(line))
        {
            return line;
        }
        const size_t end = m_commentEnd.empty() ? std::string::npos : line.rfind(m_commentEnd);
        if (end != std::string::npos && end + m_commentEnd.size() == line.size())
        {
            line.erase(end > 0 && line[end - 1] == ' ' ? end - 1 : end);
        }
        const size_t after = indent + m_comment.size();
        return line.erase(indent, m_comment.size() + (after < line.size() && line[after] == ' ' ? 1 : 0));
    });
}

void CodeBox::Move(size_t to, bool extend)
{
    m_now.cursor = to;
    if (!extend)
    {
        m_now.anchor = to;
    }
    m_wantedColumn = -1;
    m_lastChange = Change::None;
    m_pointed = false;
    ShowCursor();
}

void CodeBox::Step(std::vector<State> &from, std::vector<State> &to)
{
    if (from.empty())
    {
        return;
    }
    Keep(to, m_now);
    m_now = from.back();
    from.pop_back();
    m_lastChange = Change::None;
    m_wantedColumn = -1;
    ShowCursor();
}

bool CodeBox::Key(const std::string &key, int mods, const Clipboard &clipboard)
{
    const bool shift = (mods & InputMods::Shift) != 0;
    const bool command = (mods & (InputMods::Control | InputMods::Super)) != 0;
    // Word by word: Alt on a Mac, Ctrl elsewhere. Cmd goes all the way.
    const bool byWord = (mods & (InputMods::Alt | InputMods::Control)) != 0;
    const bool allTheWay = (mods & InputMods::Super) != 0;
    const auto [from, to] = GetSelection();
    const size_t cursor = m_now.cursor;

    if (key == "LEFT" || key == "RIGHT")
    {
        const bool forward = key == "RIGHT";
        if (allTheWay)
        {
            return Key(forward ? "END" : "HOME", mods & InputMods::Shift, clipboard);
        }
        const size_t place = byWord ? WordEdge(cursor, forward)
                             : from != to && !shift ? (forward ? to : from)
                             : forward ? Next(cursor) : Previous(cursor);
        Move(place, shift);
        return true;
    }
    if (key == "UP" || key == "DOWN" || key == "PAGE_UP" || key == "PAGE_DOWN")
    {
        const bool down = key == "DOWN" || key == "PAGE_DOWN";
        const int by = key.rfind("PAGE", 0) == 0 ? std::max(m_rows - 1, 1) : 1;
        const int row = RowOf(cursor) + (down ? by : -by);
        const int column = m_wantedColumn >= 0 ? m_wantedColumn : ColumnOf(cursor);
        const bool outside = allTheWay || row < 0 || row >= CountLines();
        Move(outside ? (down ? m_now.text.size() : 0) : PlaceAt(row, column), shift);
        m_wantedColumn = column;
        return true;
    }
    if (key == "HOME" || key == "END")
    {
        if (command)
        {
            Move(key == "END" ? m_now.text.size() : 0, shift);
            return true;
        }
        const size_t line = LineStart(cursor);
        const size_t text = line + Indent(m_now.text.substr(line, LineEnd(cursor) - line));
        Move(key == "END" ? LineEnd(cursor) : cursor == text ? line : text, shift);
        return true;
    }
    if (key == "BACKSPACE" || key == "DELETE")
    {
        if (from != to)
        {
            EraseSelected();
            return true;
        }
        const bool forward = key == "DELETE";
        size_t other = byWord ? WordEdge(cursor, forward) : allTheWay ? (forward ? LineEnd(cursor) : LineStart(cursor))
                       : forward ? Next(cursor) : Previous(cursor);
        const size_t line = LineStart(cursor);
        const auto step = static_cast<size_t>(m_indent);
        if (!forward && other == cursor - 1 && cursor > line && (cursor - line) % step == 0 &&
            m_now.text.find_first_not_of(' ', line) >= cursor)
        {
            other = cursor - step; // Takes back a whole step of the indent.
        }
        if (other != cursor)
        {
            Begin(byWord || allTheWay ? Change::Other : Change::Erasing);
            Splice(std::min(other, cursor), std::max(other, cursor), "");
        }
        return true;
    }
    if (key == "ENTER" || key == "KP_ENTER")
    {
        NewLine();
        return true;
    }
    if (key == "TAB")
    {
        if (shift)
        {
            EditLines([this](std::string line)
            {
                return line.erase(0, line[0] == '\t' ? 1 : std::min(Indent(line), static_cast<size_t>(m_indent)));
            });
        }
        else if (RowOf(from) != RowOf(to))
        {
            EditLines([this](const std::string &line) { return line.empty() ? line : std::string(static_cast<size_t>(m_indent), ' ') + line; });
        }
        else
        {
            Insert(std::string(static_cast<size_t>(m_indent - ColumnOf(from) % m_indent), ' '));
        }
        return true;
    }
    if (!command)
    {
        return false;
    }
    if (key == "Z" || key == "Y")
    {
        const bool redo = key == "Y" || shift;
        Step(redo ? m_redo : m_undo, redo ? m_undo : m_redo);
        return true;
    }
    if (key == "A")
    {
        Move(0, false);
        m_now.cursor = m_now.text.size(); // Selects all without scrolling to the end.
        return true;
    }
    if (key == "C" || key == "X")
    {
        if (from != to)
        {
            clipboard.set(GetSelected());
            if (key == "X")
            {
                EraseSelected();
            }
        }
        return true;
    }
    if (key == "V")
    {
        const std::string text = clipboard.get();
        if (!text.empty())
        {
            m_lastChange = Change::None; // Its own step of undo, also when it is one letter.
            Insert(text);
            m_lastChange = Change::None;
        }
        return true;
    }
    if (key == "SLASH")
    {
        ToggleComment();
        return true;
    }
    return false;
}

void CodeBox::Press(int row, int column, bool extend)
{
    const int left = m_firstColumn;
    Move(PlaceAt(std::clamp(row, 0, m_rows - 1) + m_firstRow, std::max(column, 0) + left), extend);
}

void CodeBox::Drag(int row, int column)
{
    const int down = row < 0 ? -1 : row >= m_rows ? 1 : 0;
    Scroll(down);
    Press(row, column, true);
}

void CodeBox::SelectWord()
{
    const std::string &text = m_now.text;
    size_t from = m_now.cursor;
    size_t to = from;
    while (from > 0 && IsWordPart(text[from - 1])) --from;
    while (to < text.size() && IsWordPart(text[to])) ++to;
    m_now.anchor = from;
    m_now.cursor = to;
}

bool CodeBox::GrabNumber(int row, int column)
{
    m_number.reset();
    const std::string &text = m_now.text;
    const auto isDigit = [&text](size_t at) { return at < text.size() && std::isdigit(static_cast<unsigned char>(text[at])) != 0; };
    const auto isPart = [&](size_t at) { return isDigit(at) || (at < text.size() && text[at] == '.' && (isDigit(at + 1) || (at > 0 && isDigit(at - 1)))); };
    size_t at = PlaceAt(std::clamp(row, 0, m_rows - 1) + m_firstRow, std::max(column, 0) + m_firstColumn);
    // Its unit is easier to hit than one digit: 5px
    size_t from = at;
    while (from > 0 && std::isalpha(static_cast<unsigned char>(text[from - 1]))) --from;
    from = isPart(at) || !isPart(from - 1) ? at : from;
    while (from > 0 && isPart(from - 1)) --from;
    size_t to = from;
    while (isPart(to)) ++to;
    // Digits in a name or in a color such as #00ff00 are no number.
    const char before = from > 0 ? text[from - 1] : ' ';
    size_t word = from;
    while (word > 0 && IsWordPart(text[word - 1])) --word;
    if (from == to || IsWordPart(before) || before == '#' || (word > 0 && text[word - 1] == '#') || std::count(text.begin() + static_cast<long>(from), text.begin() + static_cast<long>(to), '.') > 1)
    {
        return false;
    }
    if (before == '-' && (from == 1 || !(IsWordPart(text[from - 2]) || text[from - 2] == ')')))
    {
        --from;
    }
    Number number;
    number.at = from;
    number.size = to - from;
    const std::string written = text.substr(from, to - from);
    number.start = std::strtod(written.c_str(), nullptr);
    const size_t point = written.find('.');
    number.digits = point == std::string::npos ? 0 : static_cast<int>(written.size() - point - 1);
    m_number = number;
    Move(to, false);
    m_now.anchor = from;
    return true;
}

void CodeBox::TurnNumber(int steps)
{
    if (!m_number || steps == m_number->steps)
    {
        return;
    }
    m_number->steps = steps;
    const double least = m_number->start < 0.0 ? -1e9 : 0.0;
    const double value = std::max(m_number->start + steps * std::pow(10.0, -m_number->digits), least);
    char written[40];
    std::snprintf(written, sizeof(written), "%.*f", m_number->digits, value);
    const std::string number = std::strtod(written, nullptr) == 0.0 && written[0] == '-' ? written + 1 : written;
    if (!m_number->changed)
    {
        Begin(Change::Other);
        m_number->changed = true;
    }
    m_now.text.replace(m_number->at, m_number->size, number);
    m_number->size = number.size();
    m_now.anchor = m_number->at;
    m_now.cursor = m_lastPlace = m_number->at + number.size();
}

void CodeBox::SetSize(int rows, int columns)
{
    m_rows = std::max(rows, 1);
    m_columns = std::max(columns, 1);
}

void CodeBox::Scroll(int rows, int columns)
{
    m_firstRow = std::clamp(m_firstRow + rows, 0, std::max(CountLines() - 1, 0));
    int longest = 0;
    for (int row = m_firstRow; row < std::min(m_firstRow + m_rows, CountLines()); ++row)
    {
        longest = std::max(longest, ColumnOf(LineEnd(StartOf(row))));
    }
    const int most = std::max(m_firstColumn, longest + 1 - m_columns);
    m_firstColumn = std::clamp(m_firstColumn + columns, 0, std::max(most, 0));
}

void CodeBox::ShowCursor()
{
    const int row = RowOf(m_now.cursor);
    const int column = ColumnOf(m_now.cursor);
    m_firstRow = std::clamp(m_firstRow, std::max(row - m_rows + 1, 0), row);
    if (column < m_columns)
    {
        m_firstColumn = 0; // The start of the line shows whenever it can.
    }
    m_firstColumn = std::clamp(m_firstColumn, std::max(column - m_columns + 1, 0), column);
}

void CodeBox::GoTo(int line)
{
    const int row = std::clamp(line - 1, 0, CountLines() - 1);
    if (row < m_firstRow || row >= m_firstRow + m_rows)
    {
        m_firstRow = std::max(row - m_rows / 3, 0);
    }
    Move(StartOf(row), false);
}

void CodeBox::PointAt(int line)
{
    GoTo(line);
    m_pointed = true;
}

int CodeBox::GetCursorLine() const
{
    return RowOf(m_now.cursor) + 1;
}

int CodeBox::CountLines() const
{
    return static_cast<int>(std::count(m_now.text.begin(), m_now.text.end(), '\n')) + 1;
}

std::string CodeBox::GetLine(int line) const
{
    const size_t start = StartOf(line - 1);
    return m_now.text.substr(start, LineEnd(start) - start);
}

std::string CodeBox::GetSelected() const
{
    const auto [from, to] = GetSelection();
    return m_now.text.substr(from, to - from);
}

std::pair<size_t, size_t> CodeBox::GetSelection() const
{
    return std::minmax(m_now.cursor, m_now.anchor);
}

size_t CodeBox::LineStart(size_t at) const
{
    const size_t before = at == 0 ? std::string::npos : m_now.text.rfind('\n', at - 1);
    return before == std::string::npos ? 0 : before + 1;
}

size_t CodeBox::LineEnd(size_t at) const
{
    return std::min(m_now.text.find('\n', at), m_now.text.size());
}

size_t CodeBox::StartOf(int row) const
{
    size_t start = 0;
    for (; row > 0; --row)
    {
        const size_t end = m_now.text.find('\n', start);
        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }
    return start;
}

int CodeBox::RowOf(size_t at) const
{
    return static_cast<int>(std::count(m_now.text.begin(), m_now.text.begin() + static_cast<long>(at), '\n'));
}

int CodeBox::ColumnOf(size_t at) const
{
    int column = 0;
    for (size_t i = LineStart(at); i < at; ++i)
    {
        column += Width(m_now.text[i]);
    }
    return column;
}

size_t CodeBox::PlaceAt(int row, int column) const
{
    size_t at = StartOf(row);
    const size_t end = LineEnd(at);
    for (int reached = 0; at < end; at = Next(at))
    {
        const int width = Width(m_now.text[at]);
        if (reached + (width + 1) / 2 > column)
        {
            break;
        }
        reached += width;
    }
    return std::min(at, end);
}

size_t CodeBox::Next(size_t at) const
{
    if (at < m_now.text.size())
    {
        ++at;
        while (at < m_now.text.size() && Continues(m_now.text[at])) ++at;
    }
    return at;
}

size_t CodeBox::Previous(size_t at) const
{
    if (at > 0)
    {
        --at;
        while (at > 0 && Continues(m_now.text[at])) --at;
    }
    return at;
}

size_t CodeBox::WordEdge(size_t at, bool forward) const
{
    const std::string &text = m_now.text;
    if (forward)
    {
        while (at < text.size() && !IsWordPart(text[at])) ++at;
        while (at < text.size() && IsWordPart(text[at])) ++at;
    }
    else
    {
        while (at > 0 && !IsWordPart(text[at - 1])) --at;
        while (at > 0 && IsWordPart(text[at - 1])) --at;
    }
    return at;
}

std::string CodeBox::ToHtml(const std::map<int, std::string> &marks, bool focused, float columnWidth, int rowHeight)
{
    if (m_colors && m_colored != m_now.text)
    {
        m_colored = m_now.text;
        m_letters = m_colors(m_now.text);
    }
    const auto [from, to] = GetSelection();
    const int cursorRow = RowOf(m_now.cursor);
    const int last = std::min(m_firstRow + m_rows, CountLines());
    size_t at = StartOf(m_firstRow);
    std::string html;
    for (int row = m_firstRow; row < last; ++row)
    {
        const auto mark = marks.find(row + 1);
        html += "<div class=\"code-row";
        html += mark != marks.end() ? " code-wrong" : (focused || m_pointed) && row == cursorRow ? " code-here" : "";
        char start[96];
        std::snprintf(start, sizeof(start), "\" style=\"height: %dpx;\"><span class=\"code-number\">%*d  </span>",
                      rowHeight, Gutter - 2, row + 1);
        html += start;

        // Neighbors that look the same share a span.
        std::string open;
        const auto show = [&](const std::string &look, const std::string &text)
        {
            if (look != open)
            {
                html += open.empty() ? "" : "</span>";
                html += look.empty() ? "" : "<span class=\"" + look + "\">";
                open = look;
            }
            html += text;
        };
        const size_t end = LineEnd(at);
        int column = 0;
        for (; at < end; ++at)
        {
            const char c = m_now.text[at];
            for (int cell = 0; cell < Width(c); ++cell, ++column)
            {
                if (column >= m_firstColumn && column < m_firstColumn + m_columns)
                {
                    const char letter = at < m_letters.size() ? m_letters[at] : ' ';
                    std::string look = letter == ' ' ? "" : std::string("code-") + letter;
                    if (at >= from && at < to)
                    {
                        look += look.empty() ? "code-selected" : " code-selected";
                    }
                    show(look, c == '\t' ? " " : Escape(c));
                }
            }
        }
        const int shown = column - m_firstColumn;
        if (end >= from && end < to && shown >= 0 && shown < m_columns)
        {
            show("code-selected", " "); // The end of the line is selected too.
        }
        show("", "");
        if (mark != marks.end() && m_columns - shown > 16)
        {
            const auto room = static_cast<size_t>(m_columns - std::max(shown, 0) - 3);
            const std::string &text = mark->second;
            html += "<span class=\"code-mistake\">   ";
            for (const char c : text.size() > room ? text.substr(0, room - 3) + "..." : text)
            {
                html += Escape(c);
            }
            html += "</span>";
        }
        if (focused && row == cursorRow)
        {
            const int cursor = ColumnOf(m_now.cursor) - m_firstColumn;
            if (cursor >= 0 && cursor <= m_columns)
            {
                char caret[96];
                std::snprintf(caret, sizeof(caret), "<div class=\"code-cursor\" style=\"left: %.2fpx; height: %dpx;\"></div>",
                              columnWidth * static_cast<float>(cursor + Gutter), rowHeight);
                html += caret;
            }
        }
        html += "</div>";
        at = end + 1;
    }
    return html;
}

std::string ColorShaderCode(const std::string &text)
{
    static const std::set<std::string> words = {
        "if", "else", "for", "while", "do", "return", "break", "continue", "discard", "switch", "case", "default",
        "const", "in", "out", "inout", "uniform", "layout", "struct", "true", "false", "precision", "flat", "smooth"};
    static const std::set<std::string> types = {
        "void", "bool", "int", "uint", "float", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "uvec2", "uvec3",
        "uvec4", "bvec2", "bvec3", "bvec4", "mat2", "mat3", "mat4", "sampler2D", "samplerCube", "sampler2DShadow"};

    std::string letters(text.size(), ' ');
    const auto color = [&](size_t from, size_t to, char letter)
    {
        std::fill(letters.begin() + static_cast<long>(from), letters.begin() + static_cast<long>(to), letter);
        return to;
    };
    bool lineStarts = true;
    for (size_t at = 0; at < text.size();)
    {
        const char c = text[at];
        const auto lineEnd = [&] { return std::min(text.find('\n', at), text.size()); };
        if (text.compare(at, 2, "//") == 0)
        {
            at = color(at, lineEnd(), 'c');
        }
        else if (text.compare(at, 2, "/*") == 0)
        {
            const size_t end = text.find("*/", at + 2);
            at = color(at, end == std::string::npos ? text.size() : end + 2, 'c');
        }
        else if (c == '#' && lineStarts)
        {
            at = color(at, lineEnd(), 'd');
        }
        else if (std::isdigit(static_cast<unsigned char>(c)) ||
                 (c == '.' && at + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[at + 1]))))
        {
            size_t end = at + 1;
            while (end < text.size() && (IsWordPart(text[end]) || text[end] == '.')) ++end;
            at = color(at, end, 'n');
        }
        else if (IsWordPart(c))
        {
            size_t end = at;
            while (end < text.size() && IsWordPart(text[end])) ++end;
            const std::string word = text.substr(at, end - at);
            const char letter = words.count(word) ? 'k' : types.count(word) ? 't'
                                : end < text.size() && text[end] == '(' ? 'f' : ' ';
            at = color(at, end, letter);
        }
        else
        {
            ++at;
        }
        lineStarts = at > 0 && (text[at - 1] == '\n' || (lineStarts && std::isspace(static_cast<unsigned char>(text[at - 1]))));
    }
    return letters;
}
