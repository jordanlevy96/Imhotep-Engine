/** @file CodeLanguage.cpp The languages of the code panel, and colors for those of UI pages. */
#include "editor/CodeLanguage.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <set>

namespace
{
    bool IsWordPart(char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
    }

    bool IsSpace(char c)
    {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    }

    /// A text and the letters for it, filled from the start
    class Painter
    {
    public:
        explicit Painter(const std::string &text) : m_text(text), m_letters(text.size(), ' ') {}

        size_t at = 0;

        bool IsAtEnd() const { return at >= m_text.size(); }
        char Now() const { return m_text[at]; }
        bool Sees(const std::string &what) const { return m_text.compare(at, what.size(), what) == 0; }

        void To(size_t end, char letter)
        {
            end = std::min(end, m_text.size());
            std::fill(m_letters.begin() + static_cast<long>(at), m_letters.begin() + static_cast<long>(std::max(end, at)), letter);
            at = std::max(end, at);
        }

        /// Up to and with the next @p end, or to the end of the text
        void Past(const std::string &end, size_t from, char letter)
        {
            const size_t found = m_text.find(end, from);
            To(found == std::string::npos ? m_text.size() : found + end.size(), letter);
        }

        template <typename Check> void While(const Check &check, char letter)
        {
            size_t end = at;
            while (end < m_text.size() && check(m_text[end])) ++end;
            To(end, letter);
        }

        std::string Take() { return std::move(m_letters); }

    private:
        const std::string &m_text;
        std::string m_letters;
    };
}

const CodeLanguage &CodeLanguage::Of(const std::string &path)
{
    static const std::map<std::string, CodeLanguage> languages = {
        {".shader", {ColorShaderCode, "//", "", 4, false, "shaders/words.yaml", "void main()"}},
        {".html", {ColorHtml, "<!--", "-->", 2, true, "ui/words/html.yaml", "<body"}},
        {".css", {ColorCss, "/*", "*/", 4, true, "ui/words/css.yaml", ""}},
        {".lua", {ColorLua, "--", "", 4, false, "", ""}},
        {".yaml", {ColorYaml, "#", "", 2, false, "ui/words/table.yaml", "columns:"}}}; // Of these, the panel shows data tables.
    static const CodeLanguage other{nullptr, "//", "", 4, false, "", ""};
    const auto found = languages.find(std::filesystem::path(path).extension().string());
    return found != languages.end() ? found->second : other;
}

std::string ColorHtml(const std::string &text)
{
    Painter paint(text);
    while (!paint.IsAtEnd())
    {
        const size_t next = paint.at + 1;
        if (paint.Sees("<!--"))
        {
            paint.Past("-->", paint.at + 4, 'c');
        }
        else if (paint.Sees("{{"))
        {
            paint.Past("}}", paint.at, 'f');
        }
        else if (paint.Now() != '<' || next >= text.size() || !(std::isalpha(static_cast<unsigned char>(text[next])) || text[next] == '/' || text[next] == '!'))
        {
            paint.To(next, ' ');
        }
        else
        {
            paint.To(next, 'k');
            paint.While([](char c) { return !IsSpace(c) && c != '>'; }, 'k');
            while (!paint.IsAtEnd() && paint.Now() != '>' && paint.Now() != '<')
            {
                if (IsSpace(paint.Now()) || paint.Now() == '=' || paint.Now() == '/')
                {
                    paint.To(paint.at + 1, ' ');
                    continue;
                }
                // What the engine reads as Lua looks different from plain attributes.
                const bool isLua = paint.Now() == '@' || paint.Now() == ':' || paint.Sees("v-");
                if (paint.Now() != '"' && paint.Now() != '\'')
                {
                    paint.While([](char c) { return !IsSpace(c) && c != '=' && c != '>' && c != '<'; }, isLua ? 'd' : 't');
                }
                paint.While([](char c) { return IsSpace(c) || c == '='; }, ' ');
                if (!paint.IsAtEnd() && (paint.Now() == '"' || paint.Now() == '\''))
                {
                    paint.Past(std::string(1, paint.Now()), paint.at + 1, isLua ? 'f' : 'n');
                }
            }
            if (!paint.IsAtEnd() && paint.Now() == '>')
            {
                paint.To(paint.at + 1, 'k');
            }
        }
    }
    return paint.Take();
}

std::string ColorCss(const std::string &text)
{
    Painter paint(text);
    bool inside = false; ///< Of a rule, where the lines are properties
    bool isValue = false;
    while (!paint.IsAtEnd())
    {
        const char c = paint.Now();
        if (paint.Sees("/*"))
        {
            paint.Past("*/", paint.at + 2, 'c');
        }
        else if (c == '{' || c == '}' || c == ';' || (inside && c == ':'))
        {
            inside = c == '{' || (inside && c != '}');
            isValue = c == ':';
            paint.To(paint.at + 1, ' ');
        }
        else if (c == '@')
        {
            paint.While([](char d) { return d != '{' && d != ';' && d != '\n'; }, 'd');
        }
        else
        {
            paint.To(paint.at + 1, IsSpace(c) ? ' ' : isValue ? 'n' : inside ? 't' : 'k');
        }
    }
    return paint.Take();
}

std::string ColorLua(const std::string &text)
{
    static const std::set<std::string> words = {
        "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in", "local", "nil", "not",
        "or", "repeat", "return", "then", "true", "until", "while"};
    Painter paint(text);
    while (!paint.IsAtEnd())
    {
        const char c = paint.Now();
        if (paint.Sees("--[["))
        {
            paint.Past("]]", paint.at, 'c');
        }
        else if (paint.Sees("--"))
        {
            paint.To(text.find('\n', paint.at), 'c');
        }
        else if (c == '"' || c == '\'')
        {
            size_t end = paint.at + 1;
            while (end < text.size() && text[end] != c && text[end] != '\n') end += text[end] == '\\' ? 2 : 1;
            paint.To(end + 1, 'n');
        }
        else if (std::isdigit(static_cast<unsigned char>(c)))
        {
            paint.While([](char d) { return IsWordPart(d) || d == '.'; }, 'n');
        }
        else if (IsWordPart(c))
        {
            size_t end = paint.at;
            while (end < text.size() && IsWordPart(text[end])) ++end;
            const bool isWord = words.count(text.substr(paint.at, end - paint.at)) != 0;
            paint.To(end, isWord ? 'k' : end < text.size() && text[end] == '(' ? 'f' : ' ');
        }
        else
        {
            paint.To(paint.at + 1, ' ');
        }
    }
    return paint.Take();
}

std::string ColorYaml(const std::string &text)
{
    Painter paint(text);
    while (!paint.IsAtEnd())
    {
        const char c = paint.Now();
        const bool starts = paint.at == 0 || IsSpace(text[paint.at - 1]);
        if (c == '#' && starts)
        {
            paint.To(text.find('\n', paint.at), 'c');
        }
        else if (c == '"' || (c == '\'' && starts))
        {
            paint.Past(std::string(1, c), paint.at + 1, 'n');
        }
        else if (IsWordPart(c))
        {
            // Up to where the value or the name ends, which can have spaces in it.
            size_t end = paint.at;
            while (end < text.size() && text.find_first_of(":,[]{}\n", end) != end && text.compare(end, 2, " #") != 0) ++end;
            const bool isName = end < text.size() && text[end] == ':';
            paint.To(std::max(end, paint.at + 1), !isName ? 'n' : paint.at == 0 || text[paint.at - 1] == '\n' ? 'k' : 't');
        }
        else
        {
            paint.To(paint.at + 1, ' ');
        }
    }
    return paint.Take();
}
