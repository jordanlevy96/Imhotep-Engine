/** @file StyleText.cpp Reads CSS with the place of each part, and writes single declarations. */
#include "editor/StyleText.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
    bool IsSpace(char c)
    {
        return std::isspace(static_cast<unsigned char>(c)) != 0;
    }

    bool IsNamePart(char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || static_cast<unsigned char>(c) >= 0x80;
    }

    std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    /// If a comment, text in quotes or bracket starts here, the place after it, or else the next place
    size_t Step(const std::string &text, size_t at, size_t to)
    {
        if (text.compare(at, 2, "/*") == 0)
        {
            const size_t end = text.find("*/", at + 2);
            return end == std::string::npos ? to : std::min(end + 2, to);
        }
        if (text[at] == '"' || text[at] == '\'')
        {
            const size_t end = text.find(text[at], at + 1);
            return end == std::string::npos ? to : std::min(end + 1, to);
        }
        if (text[at] == '(' || text[at] == '[')
        {
            const char close = text[at] == '(' ? ')' : ']';
            for (++at; at < to && text[at] != close;)
            {
                at = Step(text, at, to);
            }
            return std::min(at + 1, to);
        }
        return at + 1;
    }

    bool IsComment(const std::string &text, size_t at)
    {
        return text.compare(at, 2, "/*") == 0;
    }

    size_t SkipBlank(const std::string &text, size_t at, size_t to)
    {
        while (at < to && (IsSpace(text[at]) || IsComment(text, at)))
        {
            at = IsComment(text, at) ? Step(text, at, to) : at + 1;
        }
        return at;
    }

    std::string WithoutComments(const std::string &text, size_t from, size_t to)
    {
        std::string plain;
        for (size_t at = from; at < to;)
        {
            const size_t next = Step(text, at, to);
            plain += IsComment(text, at) ? "" : text.substr(at, next - at);
            at = next;
        }
        const size_t end = plain.find_last_not_of(" \t\r\n");
        return end == std::string::npos ? "" : plain.substr(0, end + 1);
    }

    /// Where the last thing in a part of the text ends that is not blank or a comment
    size_t PlainEnd(const std::string &text, size_t from, size_t to)
    {
        size_t end = from;
        for (size_t at = SkipBlank(text, from, to); at < to; at = SkipBlank(text, at, to))
        {
            at = end = Step(text, at, to);
        }
        return end;
    }

    std::vector<StyleDeclaration> ReadDeclarations(const std::string &text, size_t from, size_t to)
    {
        std::vector<StyleDeclaration> declarations;
        for (size_t at = SkipBlank(text, from, to); at < to; at = SkipBlank(text, at, to))
        {
            size_t colon = std::string::npos;
            size_t end = at;
            for (; end < to && text[end] != ';'; end = Step(text, end, to))
            {
                colon = text[end] == ':' && colon == std::string::npos ? end : colon;
            }
            if (colon != std::string::npos)
            {
                StyleDeclaration found;
                found.start = at;
                found.name = Lower(WithoutComments(text, at, colon));
                found.valueStart = SkipBlank(text, colon + 1, end);
                found.valueEnd = end;
                std::string value = WithoutComments(text, found.valueStart, end);
                if (const size_t mark = value.rfind('!'); mark != std::string::npos && Lower(value).find("important", mark) != std::string::npos)
                {
                    found.important = true;
                    found.valueEnd = text.rfind('!', end);
                    value = WithoutComments(value, 0, mark);
                }
                found.valueEnd = PlainEnd(text, found.valueStart, found.valueEnd);
                found.value = value;
                found.end = end < to ? end + 1 : found.important ? PlainEnd(text, at, to) : found.valueEnd;
                declarations.push_back(std::move(found));
            }
            at = std::min(end + 1, to);
        }
        return declarations;
    }

    size_t LineStart(const std::string &text, size_t at)
    {
        const size_t line = at == 0 ? std::string::npos : text.rfind('\n', at - 1);
        return line == std::string::npos ? 0 : line + 1;
    }

    /// The spaces before a place, if nothing else is on its line before it
    std::optional<std::string> IndentAt(const std::string &text, size_t at)
    {
        const size_t line = LineStart(text, at);
        const std::string before = text.substr(line, at - line);
        return before.find_first_not_of(" \t") == std::string::npos ? std::make_optional(before) : std::nullopt;
    }
}

std::vector<StyleRule> StyleText::ReadRules(const std::string &text, size_t from, size_t to)
{
    to = std::min(to, text.size());
    std::vector<StyleRule> rules;
    for (size_t at = SkipBlank(text, from, to); at < to; at = SkipBlank(text, at, to))
    {
        size_t open = at;
        while (open < to && text[open] != '{' && text[open] != ';' && text[open] != '}') open = Step(text, open, to);
        if (open >= to || text[open] != '{')
        {
            at = std::min(open + 1, to); // Such as @import
            continue;
        }
        size_t close = open + 1;
        for (int depth = 1; close < to; close = Step(text, close, to))
        {
            depth += text[close] == '{' ? 1 : text[close] == '}' ? -1 : 0;
            if (depth == 0)
            {
                break;
            }
        }
        const std::string head = WithoutComments(text, at, open);
        if (Lower(head).rfind("@media", 0) == 0)
        {
            for (StyleRule rule : ReadRules(text, open + 1, close))
            {
                if (rule.media.empty()) // One in another @media would need both.
                {
                    rule.media = head.substr(6);
                    rules.push_back(std::move(rule));
                }
            }
        }
        else if (head[0] != '@')
        {
            rules.push_back({head, "", at, open + 1, close, ReadDeclarations(text, open + 1, close)});
        }
        at = std::min(close + 1, to);
    }
    return rules;
}

StyleRule StyleText::ReadAttribute(const std::string &text, size_t from, size_t to)
{
    return {"", "", from, from, to, ReadDeclarations(text, from, to)};
}

std::string StyleText::Change(const std::string &text, const StyleDeclaration &declaration, const std::string &value)
{
    std::string changed = text;
    const bool joins = declaration.valueStart == declaration.valueEnd && declaration.important;
    return changed.replace(declaration.valueStart, declaration.valueEnd - declaration.valueStart, joins ? value + " " : value);
}

std::string StyleText::Add(const std::string &text, const StyleRule &rule, const std::string &name, const std::string &value)
{
    std::string changed = text;
    const std::string line = name + ": " + value + ";";
    if (rule.declarations.empty())
    {
        if (rule.selector.empty())
        {
            return changed.insert(rule.inside, name + ": " + value);
        }
        const std::string indent = IndentAt(text, rule.start).value_or("");
        // A comment in there stays.
        size_t end = rule.end;
        while (end > rule.inside && IsSpace(text[end - 1])) --end;
        return changed.replace(end, rule.end - end, "\n" + indent + "    " + line + "\n" + indent);
    }

    const StyleDeclaration &last = rule.declarations.back();
    const bool closed = text[last.end - 1] == ';';
    const auto indent = IndentAt(text, last.start);
    size_t at = last.end;
    if (indent)
    {
        // A comment behind the last one belongs to it.
        const size_t lineEnd = std::min(text.find('\n', at), rule.end);
        const size_t after = SkipBlank(text, at, rule.end);
        at = after >= lineEnd ? lineEnd : at;
        while (at > last.end && IsSpace(text[at - 1])) --at;
    }
    const std::string added = rule.selector.empty() ? name + ": " + value + (closed ? ";" : "") : line;
    changed.insert(at, (indent && !rule.selector.empty() ? "\n" + *indent : std::string(" ")) + added);
    if (!closed)
    {
        changed.insert(last.end, ";");
    }
    return changed;
}

std::string StyleText::Remove(const std::string &text, const StyleDeclaration &declaration)
{
    std::string changed = text;
    const size_t lineEnd = std::min(text.find('\n', declaration.end), text.size());
    if (IndentAt(text, declaration.start) && lineEnd < text.size() &&
        text.find_first_not_of(" \t\r", declaration.end) == lineEnd)
    {
        const size_t line = LineStart(text, declaration.start);
        return changed.erase(line, lineEnd + 1 - line);
    }
    size_t start = declaration.start;
    size_t end = declaration.end;
    if (end < text.size() && text[end] == ' ')
    {
        ++end;
    }
    else
    {
        while (start > 0 && text[start - 1] == ' ') --start;
    }
    return changed.erase(start, end - start);
}

std::vector<std::string> StyleText::Split(const std::string &value)
{
    std::vector<std::string> parts;
    for (size_t at = SkipBlank(value, 0, value.size()); at < value.size(); at = SkipBlank(value, at, value.size()))
    {
        size_t end = at;
        while (end < value.size() && !IsSpace(value[end])) end = Step(value, end, value.size());
        parts.push_back(value.substr(at, end - at));
        at = end;
    }
    return parts;
}

std::vector<std::string> StyleText::SplitSelectors(const std::string &selector)
{
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t at = 0; at <= selector.size(); at = at < selector.size() ? Step(selector, at, selector.size()) : at + 1)
    {
        if (at == selector.size() || selector[at] == ',')
        {
            const size_t first = SkipBlank(selector, start, at);
            parts.push_back(WithoutComments(selector, first, at));
            start = at + 1;
        }
    }
    return parts;
}

std::vector<std::string> StyleText::NamesOfTarget(const std::string &selector)
{
    size_t start = 0;
    for (size_t at = 0; at < selector.size(); at = Step(selector, at, selector.size()))
    {
        if (IsSpace(selector[at]) || selector[at] == '>' || selector[at] == '+' || selector[at] == '~')
        {
            start = at + 1;
        }
    }
    std::vector<std::string> names;
    for (size_t at = start; at < selector.size();)
    {
        const bool marked = selector[at] == '.' || selector[at] == '#';
        size_t end = at + (marked ? 1 : 0);
        while (end < selector.size() && IsNamePart(selector[end])) ++end;
        if (end > at + (marked ? 1 : 0))
        {
            names.push_back(selector.substr(at, end - at));
            at = end;
            continue;
        }
        at = Step(selector, at, selector.size());
        if (at <= selector.size() && selector[at - 1] == ':') // The name of a state, such as :hover
        {
            while (at < selector.size() && (IsNamePart(selector[at]) || selector[at] == ':')) ++at;
        }
    }
    return names;
}

std::optional<StyleLength> StyleLength::Read(const std::string &text)
{
    // Not strtod alone, which also takes "inf".
    if (text.empty() || text.find_first_of("0123456789") > 2 || text.find_first_not_of("+-.0123456789") == 0)
    {
        return std::nullopt;
    }
    char *end = nullptr;
    StyleLength length;
    length.number = std::strtod(text.c_str(), &end);
    length.unit = Lower(end);
    const bool isUnit = std::all_of(length.unit.begin(), length.unit.end(), [](unsigned char c) { return std::isalpha(c) || c == '%'; });
    return isUnit && std::isfinite(length.number) ? std::make_optional(length) : std::nullopt;
}

std::string StyleLength::Write(double number, const std::string &unit)
{
    char text[48];
    std::snprintf(text, sizeof(text), "%.2f", number);
    std::string written = text;
    written.erase(written.find_last_not_of('0') + 1);
    if (written.back() == '.')
    {
        written.pop_back();
    }
    return (written == "-0" ? "0" : written) + unit;
}
