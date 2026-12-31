/** @file PageSource.cpp Reads HTML and CSS to find elements, expressions and unfinished parts. */
#include "editor/PageSource.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>

namespace
{
    bool IsSpace(char c)
    {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    }

    bool IsLetter(char c)
    {
        return std::isalpha(static_cast<unsigned char>(c)) != 0;
    }

    std::string Trim(const std::string &text)
    {
        size_t from = 0, to = text.size();
        while (from < to && IsSpace(text[from])) ++from;
        while (to > from && IsSpace(text[to - 1])) --to;
        return text.substr(from, to - from);
    }

    /// Lines of places in a text, for places that only grow
    class LineCounter
    {
    public:
        explicit LineCounter(const std::string &text) : m_text(text) {}

        int At(size_t place)
        {
            if (place < m_place)
            {
                m_place = 0;
                m_line = 1;
            }
            m_line += static_cast<int>(std::count(m_text.begin() + static_cast<long>(m_place),
                                                  m_text.begin() + static_cast<long>(std::min(place, m_text.size())), '\n'));
            m_place = std::min(place, m_text.size());
            return m_line;
        }

    private:
        const std::string &m_text;
        size_t m_place = 0;
        int m_line = 1;
    };

    /// Tags that have no end
    const std::set<std::string> kSingle{"area", "base", "br", "col", "embed", "hr", "img", "input",
                                        "link", "meta", "param", "source", "track", "wbr"};
    /// Tags whose end may be left out
    const std::set<std::string> kLoose{"html", "head", "body", "p", "li", "dt", "dd", "option", "tr", "td", "th",
                                       "thead", "tbody", "tfoot", "colgroup"};

    /// A tag as it stands in the text, for matching ends to starts
    struct Tag
    {
        std::string name;
        int line = 0;
        int indent = -1; ///< Spaces before it, or -1 if something else is on its line first
        bool isEnd = false;
        int element = -1; ///< Place in PageSource::elements, for a start
    };

    /// The next tag, end or comment. A < before anything else is text, as in "1 < 2".
    size_t FindTag(const std::string &html, size_t from)
    {
        size_t at = html.find('<', from);
        while (at != std::string::npos && (at + 1 == html.size() || (!IsLetter(html[at + 1]) && html[at + 1] != '/' && html[at + 1] != '!')))
        {
            at = html.find('<', at + 1);
        }
        return at;
    }

    int IndentOf(const std::string &text, size_t at)
    {
        size_t start = at;
        while (start > 0 && (text[start - 1] == ' ' || text[start - 1] == '\t')) --start;
        return start == 0 || text[start - 1] == '\n' ? static_cast<int>(at - start) : -1;
    }

    /**
     * Finds starts without an end and ends without a start, and tells every element its parent.
     * @param byIndent Take an end for the start that is as far in, when both are first on their lines. A missing end
     *                 then shows where it is missing, not at the outermost element, which is what is left over.
     */
    std::vector<CodeMistake> Match(const std::vector<Tag> &tags, bool byIndent, std::vector<PageSource::Element> *elements)
    {
        std::vector<CodeMistake> mistakes;
        std::vector<const Tag *> open;
        const auto close = [&](size_t down)
        {
            for (; open.size() > down; open.pop_back())
            {
                if (kLoose.count(open.back()->name) == 0)
                {
                    mistakes.push_back({open.back()->line, "This <" + open.back()->name + "> has no </" + open.back()->name + ">."});
                }
            }
        };
        for (const Tag &tag : tags)
        {
            if (!tag.isEnd)
            {
                if (elements)
                {
                    (*elements)[static_cast<size_t>(tag.element)].parent = open.empty() ? -1 : open.back()->element;
                }
                if (kSingle.count(tag.name) == 0)
                {
                    open.push_back(&tag);
                }
                continue;
            }
            size_t match = open.size();
            size_t aligned = open.size();
            for (size_t i = open.size(); i-- > 0;)
            {
                if (open[i]->name == tag.name)
                {
                    match = match == open.size() ? i : match;
                    if (tag.indent >= 0 && open[i]->indent == tag.indent)
                    {
                        aligned = i;
                        break;
                    }
                }
            }
            if (match == open.size())
            {
                mistakes.push_back({tag.line, "This </" + tag.name + "> has no <" + tag.name + ">."});
                continue;
            }
            const bool misplaced = byIndent && tag.indent >= 0 && open[match]->indent >= 0;
            if (misplaced && aligned == open.size() && open[match]->indent < tag.indent)
            {
                mistakes.push_back({tag.line, "This </" + tag.name + "> has no <" + tag.name + ">."});
                continue;
            }
            match = misplaced && aligned < open.size() ? aligned : match;
            close(match + 1);
            open.pop_back();
        }
        close(0);
        std::stable_sort(mistakes.begin(), mistakes.end(),
                         [](const CodeMistake &a, const CodeMistake &b) { return a.line < b.line; });
        return mistakes;
    }

    void AddBraces(const std::string &text, int line, std::vector<PageSource::Expression> &expressions,
                   std::vector<CodeMistake> &mistakes)
    {
        LineCounter lines(text);
        for (size_t open = text.find("{{"); open != std::string::npos; open = text.find("{{", open + 2))
        {
            const int at = line + lines.At(open) - 1;
            const size_t end = text.find("}}", open);
            if (end == std::string::npos || text.find("{{", open + 2) < end)
            {
                mistakes.push_back({at, "This {{ has no }}."});
                continue;
            }
            expressions.push_back({Trim(text.substr(open + 2, end - open - 2)), at});
        }
    }

    bool StartsWith(const std::string &text, const std::string &start)
    {
        return text.compare(0, start.size(), start) == 0;
    }

    /// The condition of each `name: condition` in a :class, or the whole of it if it is plain Lua
    void AddClasses(const PageSource::Attribute &attribute, std::vector<PageSource::Expression> &expressions)
    {
        const std::string value = Trim(attribute.value);
        if (value.empty() || value[0] != '{')
        {
            expressions.push_back({value, attribute.line, true});
            return;
        }
        // Commas in calls and texts don't part the entries.
        int depth = 0;
        char quote = 0;
        size_t colon = std::string::npos;
        for (size_t i = 1; i < value.size(); ++i)
        {
            const char c = value[i];
            if (quote)
            {
                quote = c == quote ? 0 : quote;
            }
            else if (c == '\'' || c == '"')
            {
                quote = c;
            }
            else if (c == '(' || c == '[')
            {
                ++depth;
            }
            else if (c == ')' || c == ']')
            {
                --depth;
            }
            else if (c == ':' && colon == std::string::npos)
            {
                colon = i;
            }
            else if (depth == 0 && (c == ',' || c == '}'))
            {
                if (colon != std::string::npos)
                {
                    expressions.push_back({Trim(value.substr(colon + 1, i - colon - 1)), attribute.line, true});
                }
                colon = std::string::npos;
            }
        }
    }

    void AddLua(const PageSource::Element &element, PageSource &page)
    {
        for (const auto &attribute : element.attributes)
        {
            const std::string &name = attribute.name;
            if (name[0] == '@' || StartsWith(name, "v-on:"))
            {
                page.handlers.push_back({Trim(attribute.value), attribute.line});
            }
            else if (name == ":class" || name == "v-bind:class")
            {
                AddClasses(attribute, page.expressions);
            }
            else if (name == "v-for")
            {
                const size_t in = std::min(attribute.value.find(" in "), attribute.value.find(" of "));
                if (in == std::string::npos)
                {
                    page.mistakes.push_back({attribute.line, "Write v-for as \"item in list\"."});
                    continue;
                }
                page.expressions.push_back({Trim(attribute.value.substr(in + 4)), attribute.line});
            }
            else if (name[0] == ':' || StartsWith(name, "v-"))
            {
                page.expressions.push_back({Trim(attribute.value), attribute.line, name == "v-if"});
            }
            else
            {
                AddBraces(attribute.value, attribute.line, page.expressions, page.mistakes);
            }
        }
    }

    /// Reads one start tag, from its <. Returns the place after it, or npos if it has no end.
    size_t ReadStart(const std::string &html, size_t at, LineCounter &lines, PageSource::Element &element,
                     std::vector<CodeMistake> &mistakes)
    {
        const int line = lines.At(at);
        size_t i = at + 1;
        while (i < html.size() && !IsSpace(html[i]) && html[i] != '>' && html[i] != '/' && html[i] != '<') ++i;
        element.tag = html.substr(at + 1, i - at - 1);
        std::transform(element.tag.begin(), element.tag.end(), element.tag.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        element.line = line;
        element.at = at;
        while (true)
        {
            const size_t before = i;
            while (i < html.size() && (IsSpace(html[i]) || html[i] == '/')) ++i;
            element.attributesEnd = before;
            if (i >= html.size() || html[i] == '<')
            {
                mistakes.push_back({line, "This <" + element.tag + " has no >."});
                return i >= html.size() ? std::string::npos : i;
            }
            if (html[i] == '>')
            {
                return i + 1;
            }
            PageSource::Attribute attribute;
            attribute.line = lines.At(i);
            const size_t start = i;
            while (i < html.size() && !IsSpace(html[i]) && html[i] != '=' && html[i] != '>' && html[i] != '<' &&
                   !(html[i] == '/' && i + 1 < html.size() && html[i + 1] == '>'))
            {
                ++i;
            }
            attribute.name = html.substr(start, i - start);
            if (attribute.name.find_first_of("\"'") != std::string::npos)
            {
                // The quote that ended the value before belongs to this one, so that is where one is missing.
                const int where = element.attributes.empty() ? attribute.line : element.attributes.back().line;
                mistakes.push_back({where, "A quote is missing here."});
                const size_t end = html.find('>', i);
                return end == std::string::npos ? end : end + 1;
            }
            size_t equals = i;
            while (equals < html.size() && IsSpace(html[equals])) ++equals;
            if (equals < html.size() && html[equals] == '=')
            {
                i = equals + 1;
                while (i < html.size() && IsSpace(html[i])) ++i;
                attribute.line = lines.At(i);
                if (i < html.size() && (html[i] == '"' || html[i] == '\''))
                {
                    const size_t end = html.find(html[i], i + 1);
                    if (end == std::string::npos)
                    {
                        mistakes.push_back({attribute.line, "This quote has no end."});
                        return std::string::npos;
                    }
                    attribute.value = html.substr(i + 1, end - i - 1);
                    attribute.at = i + 1;
                    i = end + 1;
                }
                else
                {
                    const size_t value = i;
                    while (i < html.size() && !IsSpace(html[i]) && html[i] != '>') ++i;
                    attribute.value = html.substr(value, i - value);
                    attribute.at = value;
                    attribute.quoted = false;
                }
            }
            if (attribute.name.empty())
            {
                ++i; // A sign on its own, such as a second =
                continue;
            }
            element.attributes.push_back(std::move(attribute));
        }
    }
}

const PageSource::Attribute *PageSource::Element::Find(const std::string &name) const
{
    const auto found = std::find_if(attributes.begin(), attributes.end(),
                                    [&](const Attribute &attribute) { return attribute.name == name; });
    return found != attributes.end() ? &*found : nullptr;
}

PageSource PageSource::Read(const std::string &html)
{
    PageSource page;
    LineCounter lines(html);
    std::vector<Tag> tags;
    std::string comment;
    size_t at = 0;
    while (at < html.size())
    {
        const size_t next = FindTag(html, at);
        const std::string text = html.substr(at, next == std::string::npos ? next : next - at);
        if (text.find_first_not_of(" \t\r\n") != std::string::npos)
        {
            comment.clear();
            AddBraces(text, lines.At(at), page.expressions, page.mistakes);
        }
        if (next == std::string::npos)
        {
            break;
        }
        at = next;
        const int line = lines.At(at);

        if (html.compare(at, 4, "<!--") == 0)
        {
            const size_t end = html.find("-->", at + 4);
            if (end == std::string::npos)
            {
                page.mistakes.push_back({line, "This <!-- has no -->."});
                break;
            }
            comment = Trim(html.substr(at + 4, end - at - 4));
            at = end + 3;
            continue;
        }
        if (html[at + 1] == '!' || html[at + 1] == '/')
        {
            const size_t end = html.find('>', at);
            const size_t other = html.find('<', at + 1);
            if (end == std::string::npos || other < end)
            {
                page.mistakes.push_back({line, "This " + Trim(html.substr(at, std::min(other, html.find('\n', at)) - at)) + " has no >."});
                at = other;
                if (at == std::string::npos)
                {
                    break;
                }
                continue;
            }
            if (html[at + 1] == '/')
            {
                std::string name = Trim(html.substr(at + 2, end - at - 2));
                std::transform(name.begin(), name.end(), name.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                tags.push_back({name, line, IndentOf(html, at), true});
            }
            comment.clear();
            at = end + 1;
            continue;
        }

        Element element;
        element.comment = comment;
        comment.clear();
        const int indent = IndentOf(html, at);
        at = ReadStart(html, at, lines, element, page.mistakes);
        const std::string tag = element.tag;
        AddLua(element, page);
        tags.push_back({tag, line, indent, false, static_cast<int>(page.elements.size())});
        page.elements.push_back(std::move(element));
        if (at == std::string::npos)
        {
            break;
        }
        if (tag == "style" || tag == "script")
        {
            const size_t end = html.find("</" + tag, at);
            at = end == std::string::npos ? html.size() : end; // Without an end, Match() says so.
        }
    }

    // A tag that can't be read makes others look wrong, so say only that.
    const bool readable = page.mistakes.empty();
    const auto plain = Match(tags, false, &page.elements);
    if (readable && !plain.empty())
    {
        const auto better = Match(tags, true, nullptr);
        page.mistakes = better.empty() ? plain : better;
    }
    return page;
}

StyleSource StyleSource::Read(const std::string &css)
{
    StyleSource style;
    LineCounter lines(css);
    struct Block
    {
        int line = 0;
        bool holdsRules = false; ///< @media and the like
    };
    std::vector<Block> open;
    size_t start = 0; ///< Of the selector or declaration that is being read
    std::string text; ///< The same without comments

    const auto declare = [&](size_t end)
    {
        const std::string declaration = Trim(text);
        if (declaration.empty() || open.empty() || open.back().holdsRules)
        {
            return;
        }
        size_t first = start;
        while (first < end && IsSpace(css[first])) ++first;
        const size_t colon = declaration.find(':');
        if (colon == std::string::npos)
        {
            style.warnings.push_back({lines.At(first), "Write it as \"name: value;\"."});
            return;
        }
        const size_t line = declaration.find('\n', colon);
        const bool nameEnds = declaration.find('\n') < colon;
        if (nameEnds || (line != std::string::npos && declaration.find(':', line) != std::string::npos))
        {
            style.warnings.push_back({lines.At(first), "This line has no ; at its end, so the next one is lost too."});
        }
    };

    for (size_t i = 0; i < css.size(); ++i)
    {
        const char c = css[i];
        if (c == '/' && css.compare(i, 2, "/*") == 0)
        {
            const size_t end = css.find("*/", i + 2);
            if (end == std::string::npos)
            {
                style.mistakes.push_back({lines.At(i), "This /* has no */."});
                return style;
            }
            if (Trim(text).empty())
            {
                start = end + 2;
            }
            i = end + 1;
        }
        else if (c == '"' || c == '\'')
        {
            const size_t end = css.find(c, i + 1);
            const size_t line = css.find('\n', i);
            if (end == std::string::npos || line < end)
            {
                style.mistakes.push_back({lines.At(i), "This quote has no end."});
                return style;
            }
            text += css.substr(i, end - i + 1);
            i = end;
        }
        else if (c == '{')
        {
            const std::string selector = Trim(text);
            if (!open.empty() && !open.back().holdsRules)
            {
                style.mistakes.push_back({open.back().line, "This { has no }."});
                open.pop_back();
            }
            size_t first = start;
            while (first < i && IsSpace(css[first])) ++first;
            open.push_back({lines.At(i), !selector.empty() && selector[0] == '@' && selector.compare(0, 5, "@font") != 0});
            text.clear();
            start = i + 1;
        }
        else if (c == '}')
        {
            declare(i);
            if (open.empty())
            {
                style.mistakes.push_back({lines.At(i), "This } has no {."});
            }
            else
            {
                open.pop_back();
            }
            text.clear();
            start = i + 1;
        }
        else if (c == ';')
        {
            declare(i);
            text.clear();
            start = i + 1;
        }
        else
        {
            text += c;
        }
    }
    for (const Block &block : open)
    {
        style.mistakes.push_back({block.line, "This { has no }."});
    }
    std::stable_sort(style.mistakes.begin(), style.mistakes.end(),
                     [](const CodeMistake &a, const CodeMistake &b) { return a.line < b.line; });
    return style;
}

int StyleSource::LayerOf(const std::string &css, const std::string &className)
{
    const std::string selector = "." + className;
    for (size_t at = css.find(selector); at != std::string::npos; at = css.find(selector, at + 1))
    {
        size_t open = at + selector.size();
        while (open < css.size() && IsSpace(css[open])) ++open;
        const size_t end = css.find('}', open);
        if (open >= css.size() || (css[open] != '{' && css[open] != ',') || end == std::string::npos)
        {
            continue;
        }
        const size_t layer = css.find("z-index", open);
        if (layer < end)
        {
            return std::atoi(css.c_str() + css.find(':', layer) + 1);
        }
    }
    return 0;
}
