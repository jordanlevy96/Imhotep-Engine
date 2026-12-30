/** @file CodeBox.h A box of code to type in: text, cursor, selection, undo and what part of it shows. */
#pragma once

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief The text of one file while it is edited
 *
 * Knows nothing of files, windows or the page: keys go in, HTML for the rows that show comes out (ToHtml()). So any
 * page can have a code box. Places are byte offsets into the text. A tab shows as four columns, and a letter outside
 * ASCII as `?`, because the page's fonts have only ASCII.
 */
class CodeBox
{
public:
    struct Clipboard
    {
        std::function<std::string()> get;
        std::function<void(const std::string &)> set;
    };

    /// Which color each byte of a text gets, one letter per byte. A space is the normal color.
    using Colors = std::function<std::string(const std::string &text)>;

    /// Columns in front of the text, with the line numbers
    static constexpr int Gutter = 6;

    explicit CodeBox(std::string text = "", Colors colors = nullptr);

    /**
     * @brief How a language writes comments, and how far in it writes what is inside of something
     * @param commentEnd Empty where a comment ends with its line
     */
    void SetHabits(const std::string &comment, const std::string &commentEnd, int indent);

    const std::string &GetText() const { return m_now.text; }
    bool CanUndo() const { return !m_undo.empty(); }
    bool CanRedo() const { return !m_redo.empty(); }

    /// Puts another text in its place, as one undo step. The cursor stays on its line.
    void Replace(const std::string &text);

    /// Types or pastes at the cursor, over what is selected.
    void Insert(const std::string &text);

    /**
     * @brief Handles a key by WindowManager's name for it
     * @param mods InputMods
     * @return false for a key that means nothing here
     */
    bool Key(const std::string &key, int mods, const Clipboard &clipboard);

    /// The mouse, by the row and column under it on screen. Outside of the box, they scroll it.
    void Press(int row, int column, bool extend);
    void Drag(int row, int column);
    void SelectWord();

    /// How much of the text there is room for
    void SetSize(int rows, int columns);
    void Scroll(int rows, int columns = 0);

    /// Puts the cursor at the start of a line, from 1, and shows it.
    void GoTo(int line);

    int GetCursorLine() const; ///< From 1
    int GetFirstLine() const { return m_firstRow + 1; }
    int CountLines() const;
    std::string GetLine(int line) const; ///< From 1
    std::string GetSelected() const;

    /**
     * @brief The rows that show, each a `div` of class `code-row`
     * @param marks What to say behind a line, by line number: its mistakes
     * @param focused Whether to show the cursor
     * @param columnWidth, rowHeight Of the font on the page, in CSS pixels
     */
    std::string ToHtml(const std::map<int, std::string> &marks, bool focused, float columnWidth, int rowHeight);

private:
    struct State
    {
        std::string text;
        size_t cursor = 0;
        size_t anchor = 0; ///< Other end of the selection, or the cursor's place
    };
    enum class Change
    {
        None,
        Typing,
        Erasing,
        Other
    };

    /// Remembers the text for undo, unless this goes on with the change before.
    void Begin(Change change);
    void Splice(size_t from, size_t to, const std::string &text);
    void Move(size_t to, bool extend);
    void Step(std::vector<State> &from, std::vector<State> &to);
    void ShowCursor();
    void NewLine();
    /// Whether what ends here holds the next line: a { or the start of an HTML element
    bool OpensAt(size_t at) const;
    void EraseSelected();
    /// Changes the start of every line that is at least partly selected.
    void EditLines(const std::function<std::string(const std::string &line)> &edit);
    void ToggleComment();

    std::pair<size_t, size_t> GetSelection() const;
    size_t LineStart(size_t at) const;
    size_t LineEnd(size_t at) const;
    size_t StartOf(int row) const; ///< Of a line, from 0
    int RowOf(size_t at) const;
    int ColumnOf(size_t at) const;
    size_t PlaceAt(int row, int column) const;
    size_t Next(size_t at) const;
    size_t Previous(size_t at) const;
    size_t WordEdge(size_t at, bool forward) const;

    State m_now;
    std::vector<State> m_undo;
    std::vector<State> m_redo;
    Change m_lastChange = Change::None;
    size_t m_lastPlace = 0; ///< Where the last change left the cursor
    int m_wantedColumn = -1; ///< Column to come back to when moving over shorter lines

    int m_firstRow = 0;
    int m_firstColumn = 0;
    int m_rows = 20;
    int m_columns = 100;

    std::string m_comment = "//";
    std::string m_commentEnd;
    int m_indent = 4;

    Colors m_colors;
    std::string m_colored; ///< Text that m_letters are for
    std::string m_letters;
};

/// Colors for shader code: c comment, d line that starts with #, k word of the language, t type, n number, f function
std::string ColorShaderCode(const std::string &text);
