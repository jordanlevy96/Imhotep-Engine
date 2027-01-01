/** @file YamlText.cpp Line-preserving YAML updates. */
#include "util/YamlText.h"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{
    constexpr int kMaxDepth = 64; ///< Also stops at an alias that contains itself.
    constexpr size_t kIndent = 2;

    /// This place can't be edited as text; the entry around it is written anew instead.
    struct CannotEdit : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    void CheckDepth(int depth)
    {
        if (depth > kMaxDepth)
        {
            throw std::runtime_error("YAML is nested too deeply");
        }
    }

    std::string CustomTag(const YAML::Node &node)
    {
        const std::string tag = node.Tag();
        return tag == "?" || tag == "!" ? std::string() : tag;
    }

    bool Same(const YAML::Node &a, const YAML::Node &b, int depth = 0)
    {
        CheckDepth(depth);
        if (a.Type() != b.Type() || CustomTag(a) != CustomTag(b))
        {
            return false;
        }
        if (a.IsScalar())
        {
            return a.Scalar() == b.Scalar();
        }
        if (a.size() != b.size())
        {
            return false;
        }
        if (a.IsSequence())
        {
            for (size_t i = 0; i < a.size(); ++i)
            {
                if (!Same(a[i], b[i], depth + 1))
                {
                    return false;
                }
            }
        }
        else if (a.IsMap())
        {
            for (const auto &entry : a)
            {
                if (!entry.first.IsScalar())
                {
                    throw std::runtime_error("Map keys must be single values");
                }
                const YAML::Node other = b[entry.first.Scalar()];
                if (!other || !Same(entry.second, other, depth + 1))
                {
                    return false;
                }
            }
        }
        return true;
    }

    // Writing values that are not in the text yet

    /// quote is the one the old value had, or 0. Inside { } and [ ] more characters need quotes.
    std::string ScalarText(const YAML::Node &node, char quote = 0, bool flow = false)
    {
        if (!CustomTag(node).empty())
        {
            throw std::runtime_error("Tagged values can't be written");
        }
        if (node.IsNull())
        {
            return "~";
        }
        const std::string &value = node.Scalar();
        YAML::Emitter output;
        if (quote == '\'' && value.find('\n') == std::string::npos)
        {
            output << YAML::SingleQuoted;
        }
        else if (quote || node.Tag() == "!" || (flow && value.find_first_of(",[]{}") != std::string::npos))
        {
            output << YAML::DoubleQuoted;
        }
        output << value;
        const std::string text = output.c_str();
        if (!output.good() || text.find('\n') != std::string::npos)
        {
            throw std::runtime_error("This value can't be written on one line");
        }
        return text;
    }

    std::string FlowText(const YAML::Node &node, int depth = 0)
    {
        CheckDepth(depth);
        if (!node.IsMap() && !node.IsSequence())
        {
            return ScalarText(node, 0, true);
        }
        if (!CustomTag(node).empty())
        {
            throw std::runtime_error("Tagged values can't be written");
        }
        std::string text;
        for (const auto &item : node)
        {
            text += text.empty() ? "" : ", ";
            text += node.IsMap() ? ScalarText(item.first, 0, true) + ": " + FlowText(item.second, depth + 1)
                                 : FlowText(item, depth + 1);
        }
        if (node.IsSequence())
        {
            return "[" + text + "]";
        }
        return text.empty() ? "{}" : "{ " + text + " }";
    }

    std::string InlineText(const YAML::Node &node)
    {
        return node.IsMap() || node.IsSequence() ? FlowText(node) : ScalarText(node);
    }

    /// x, y, z and r, g, b read best on one line, as scenes write them.
    bool IsVector(const YAML::Node &node)
    {
        return node.IsMap() && node.size() > 0 && node.size() <= 4 &&
               std::all_of(node.begin(), node.end(), [](const auto &entry)
               {
                   return entry.first.IsScalar() && entry.first.Scalar().size() == 1 && entry.second.IsScalar();
               });
    }

    /// Plain values that came from { } or [ ], or that ask for them
    bool IsShort(const YAML::Node &node)
    {
        return node.Style() == YAML::EmitterStyle::Flow && std::all_of(node.begin(), node.end(), [&](const auto &entry)
               { return node.IsMap() ? entry.second.IsScalar() : entry.IsScalar(); });
    }

    /// Whether a new value gets lines of its own
    bool IsBlock(const YAML::Node &node)
    {
        return (node.IsMap() || node.IsSequence()) && node.size() > 0 && !IsVector(node) && !IsShort(node);
    }

    std::string BlockText(const YAML::Node &node, size_t column, int depth);

    /// A list entry, from its dash.
    std::string ItemText(const YAML::Node &item, size_t column, int depth = 0)
    {
        return "- " + (item.IsMap() && item.size() > 0 ? BlockText(item, column + kIndent, depth + 1)
                                                       : InlineText(item) + "\n");
    }

    /// What follows "key:", with comment (may be empty) at the end of its first line.
    std::string ValueText(const YAML::Node &node, size_t column, const std::string &comment = {}, int depth = 0)
    {
        if (!IsBlock(node))
        {
            return " " + InlineText(node) + comment + "\n";
        }
        const size_t inner = column + kIndent;
        return comment + "\n" + std::string(inner, ' ') + BlockText(node, inner, depth + 1);
    }

    /// Whole lines at column, except that the first one starts without its indentation.
    std::string BlockText(const YAML::Node &node, size_t column, int depth)
    {
        CheckDepth(depth);
        if (!CustomTag(node).empty())
        {
            throw std::runtime_error("Tagged values can't be written");
        }
        std::string text;
        for (const auto &item : node)
        {
            text += text.empty() ? "" : std::string(column, ' ');
            text += node.IsMap() ? ScalarText(item.first) + ":" + ValueText(item.second, column, {}, depth)
                                 : ItemText(item, column, depth);
        }
        return text;
    }

    // Finding out which old list entry a new one was

    /// What tells list entries apart: an object's name, a component's type, an effect's kind.
    std::string Identity(const YAML::Node &item)
    {
        if (item.IsMap())
        {
            for (const char *key : {"name", "type", "effect"})
            {
                if (const YAML::Node value = item[key]; value && value.IsScalar())
                {
                    return std::string(key) + ":" + value.Scalar();
                }
            }
        }
        return {};
    }

    /// Adds the number of single values in both trees to total, and the equal ones to equal. A field both have with
    /// another value counts a little, which decides between two that are otherwise as much alike.
    void CountValues(const YAML::Node &a, const YAML::Node &b, double &equal, double &total, int depth = 0)
    {
        CheckDepth(depth);
        if (a && b && a.IsMap() && b.IsMap())
        {
            for (const auto &entry : a)
            {
                CountValues(entry.second, b[entry.first.Scalar()], equal, total, depth + 1);
            }
            for (const auto &entry : b)
            {
                if (!a[entry.first.Scalar()])
                {
                    ++total;
                }
            }
            return;
        }
        if (a && b && a.IsSequence() && b.IsSequence())
        {
            const size_t shared = std::min(a.size(), b.size());
            for (size_t i = 0; i < shared; ++i)
            {
                CountValues(a[i], b[i], equal, total, depth + 1);
            }
            total += static_cast<double>(std::max(a.size(), b.size()) - shared);
            return;
        }
        ++total;
        equal += !a || !b ? 0.0 : Same(a, b, depth) ? 1.0 : 0.01;
    }

    double Similarity(const YAML::Node &a, const YAML::Node &b)
    {
        double equal = 0.0;
        double total = 0.0;
        CountValues(a, b, equal, total);
        return total > 0.0 ? equal / total : 0.0;
    }

    /// For each entry of after, its index in before, or -1 if it is new.
    std::vector<int> MatchItems(const YAML::Node &before, const YAML::Node &after)
    {
        const int oldCount = static_cast<int>(before.size());
        const int newCount = static_cast<int>(after.size());
        std::vector<int> matches(after.size(), -1);
        std::vector<bool> used(before.size(), false);
        const auto take = [&](int item, int old)
        {
            matches[static_cast<size_t>(item)] = old;
            used[static_cast<size_t>(old)] = true;
        };
        // Unchanged entries. Most are still in order, so start looking after the last one found.
        int next = 0;
        for (int item = 0; item < newCount; ++item)
        {
            for (int step = 0; step < oldCount; ++step)
            {
                const int old = (next + step) % oldCount;
                if (!used[static_cast<size_t>(old)] && Same(before[old], after[item]))
                {
                    take(item, old);
                    next = old + 1;
                    break;
                }
            }
        }
        // Edited entries keep their identity. Two of a kind: the one that is most alike.
        for (int item = 0; item < newCount; ++item)
        {
            const std::string identity = Identity(after[item]);
            if (matches[static_cast<size_t>(item)] >= 0 || identity.empty())
            {
                continue;
            }
            int best = -1;
            double bestSimilarity = -1.0;
            for (int old = 0; old < oldCount; ++old)
            {
                if (used[static_cast<size_t>(old)] || Identity(before[old]) != identity)
                {
                    continue;
                }
                if (const double similarity = Similarity(before[old], after[item]); similarity > bestSimilarity)
                {
                    best = old;
                    bestSimilarity = similarity;
                }
            }
            if (best >= 0)
            {
                take(item, best);
            }
        }
        // Renamed entries: in the same place between the same neighbors, and mostly the same. Entries without a name,
        // such as a list of numbers: in the same place of a list that is as long as before.
        for (int item = 0; item < newCount; ++item)
        {
            if (matches[static_cast<size_t>(item)] >= 0)
            {
                continue;
            }
            const int from = item == 0 ? 0 : matches[static_cast<size_t>(item - 1)] + 1;
            int to = oldCount;
            for (int later = item + 1; later < newCount; ++later)
            {
                if (matches[static_cast<size_t>(later)] >= 0)
                {
                    to = matches[static_cast<size_t>(later)];
                    break;
                }
            }
            if (item > 0 && matches[static_cast<size_t>(item - 1)] < 0)
            {
                continue; // Follows a new entry.
            }
            for (int old = from; old < to; ++old)
            {
                if (used[static_cast<size_t>(old)])
                {
                    break;
                }
                const bool sameKind = before[old].Type() == after[item].Type();
                const bool named = !Identity(before[old]).empty() || !Identity(after[item]).empty();
                if (sameKind && (named ? Similarity(before[old], after[item]) > 0.6 : before.size() == after.size()))
                {
                    take(item, old);
                    break;
                }
            }
        }
        return matches;
    }

    // Lines

    bool IsBlank(const std::string &text, size_t begin, size_t end)
    {
        return text.find_first_not_of(" \t\r\n", begin) >= end;
    }

    bool StartsBlank(const std::string &lines)
    {
        return !lines.empty() && IsBlank(lines, 0, lines.find('\n'));
    }

    std::string WithoutLeadingBlanks(std::string lines)
    {
        while (StartsBlank(lines))
        {
            lines.erase(0, lines.find('\n') + 1);
        }
        return lines;
    }

    /// Puts two groups of lines together without doubling the blank line between them.
    std::string Join(const std::string &first, const std::string &second)
    {
        const bool endsBlank = first.size() > 1 && StartsBlank(first.substr(first.rfind('\n', first.size() - 2) + 1));
        return first + (endsBlank ? WithoutLeadingBlanks(second) : second);
    }

    /// The lines above an entry: comments touching it at its own indentation belong to it, the rest do not.
    std::string LinesNotOwned(const std::string &lead, size_t column)
    {
        size_t end = lead.size();
        while (end > 0)
        {
            const size_t line = end == 1 ? 0 : lead.rfind('\n', end - 2) + 1;
            if (lead.find_first_not_of(' ', line) != line + column || lead[line + column] != '#')
            {
                break;
            }
            end = line;
        }
        return IsBlank(lead, 0, end) ? std::string() : lead.substr(0, end);
    }

    /**
     * Rewrites one text, given the tree yaml-cpp read from it. Trees know where values start; ends are found here.
     * A block's region is the text from its first line (or from its first entry, when that shares a line with a
     * dash) up to the line where the next thing starts.
     */
    class TextEditor
    {
    public:
        explicit TextEditor(const std::string &text)
            : m_text(text)
        {
            m_lines.push_back(0);
            for (size_t i = 0; i < text.size(); ++i)
            {
                if (text[i] == '\n')
                {
                    m_lines.push_back(i + 1);
                }
            }
        }

        std::string Edit(const YAML::Node &before, const YAML::Node &after) const
        {
            return EditNode(before, after, 0, m_text.size());
        }

    private:
        /// An entry that stays, moves or is new (from -1), as text from its key or dash.
        struct Piece
        {
            int from = -1;
            std::string text;
        };
        struct Block
        {
            size_t column = 0;
            bool sharesLine = false; ///< The first entry comes right after a dash.
            std::vector<size_t> starts;
            std::vector<size_t> ends;
            std::vector<std::string> leads; ///< Blank and comment lines above each entry.
            std::string tail;               ///< The same, after the last one.
        };

        std::string Text(size_t begin, size_t end) const { return m_text.substr(begin, end - begin); }

        size_t PositionOf(const YAML::Node &node) const
        {
            const YAML::Mark mark = node.Mark();
            if (mark.is_null() || static_cast<size_t>(mark.line) >= m_lines.size())
            {
                throw CannotEdit("no position");
            }
            const size_t position = m_lines[static_cast<size_t>(mark.line)] + static_cast<size_t>(mark.column);
            if (position >= m_text.size())
            {
                throw CannotEdit("no position");
            }
            return position;
        }

        size_t LineOf(size_t position) const
        {
            return static_cast<size_t>(std::upper_bound(m_lines.begin(), m_lines.end(), position) - m_lines.begin()) - 1;
        }

        size_t LineEnd(size_t position) const { return std::min(m_text.find('\n', position), m_text.size()); }
        size_t NextLine(size_t position) const { return std::min(LineEnd(position) + 1, m_text.size()); }

        /// The comment that ends the line at position, with the spaces before it.
        std::string CommentAt(size_t position) const
        {
            const size_t end = LineEnd(position);
            const size_t first = m_text.find_first_not_of(" \t", position);
            return first < end && m_text[first] == '#' ? Text(position, end) : std::string();
        }

        /// Whether line is blank or a comment that belongs to an entry at column or further left.
        bool IsBetween(size_t line, size_t column) const
        {
            const size_t first = m_text.find_first_not_of(" \t\r", m_lines[line]);
            return first == std::string::npos || m_text[first] == '\n' ||
                   (m_text[first] == '#' && first - m_lines[line] <= column);
        }

        size_t ValueEnd(const YAML::Node &node, bool flow) const
        {
            const size_t begin = PositionOf(node);
            return m_text[begin] == '{' || m_text[begin] == '[' ? BracketEnd(begin) : ScalarEnd(node, begin, flow);
        }

        size_t QuoteEnd(size_t begin) const
        {
            const char quote = m_text[begin];
            for (size_t i = begin + 1; i < m_text.size(); ++i)
            {
                if (quote == '"' && m_text[i] == '\\')
                {
                    ++i;
                }
                else if (m_text[i] == quote)
                {
                    if (quote == '\'' && i + 1 < m_text.size() && m_text[i + 1] == quote)
                    {
                        ++i;
                        continue;
                    }
                    return i + 1;
                }
            }
            throw CannotEdit("open quote");
        }

        size_t BracketEnd(size_t begin) const
        {
            int open = 0;
            for (size_t i = begin; i < m_text.size(); ++i)
            {
                const char character = m_text[i];
                const char previous = i == begin ? ' ' : m_text[i - 1];
                const bool starts = std::string(" \t\n,[{:").find(previous) != std::string::npos;
                if ((character == '"' || character == '\'') && starts)
                {
                    i = QuoteEnd(i) - 1;
                }
                else if (character == '#' && (previous == ' ' || previous == '\t' || previous == '\n'))
                {
                    i = LineEnd(i);
                }
                else if (character == '{' || character == '[')
                {
                    ++open;
                }
                else if ((character == '}' || character == ']') && --open == 0)
                {
                    return i + 1;
                }
            }
            throw CannotEdit("open bracket");
        }

        size_t ScalarEnd(const YAML::Node &node, size_t begin, bool flow) const
        {
            size_t end = begin;
            if (m_text[begin] == '"' || m_text[begin] == '\'')
            {
                end = QuoteEnd(begin);
            }
            else
            {
                const size_t lineEnd = LineEnd(begin);
                for (; end < lineEnd; ++end)
                {
                    const char character = m_text[end];
                    const char after = end + 1 < lineEnd ? m_text[end + 1] : ' ';
                    const bool closes = flow && std::string(",[]{}").find(character) != std::string::npos;
                    const bool comment = character == '#' && end > begin && (m_text[end - 1] == ' ' || m_text[end - 1] == '\t');
                    const bool colon = character == ':' && (after == ' ' || after == '\t' || (flow && std::string(",[]{}").find(after) != std::string::npos));
                    if (closes || comment || colon)
                    {
                        break;
                    }
                }
                while (end > begin && (m_text[end - 1] == ' ' || m_text[end - 1] == '\t'))
                {
                    --end;
                }
            }
            // Block text (|), anchors, tags and values over several lines don't read back the same.
            const YAML::Node read = end > begin ? YAML::Load(Text(begin, end)) : YAML::Node();
            if (!node.IsScalar() || !read.IsScalar() || read.Scalar() != node.Scalar() || m_text[begin] == '&' ||
                m_text[begin] == '!' || m_text[begin] == '|' || m_text[begin] == '>')
            {
                throw CannotEdit("unknown end of value");
            }
            return end;
        }

        /// The place after the colon of a key.
        size_t ColonEnd(const YAML::Node &key, bool flow = false) const
        {
            const size_t colon = m_text.find_first_not_of(" \t", ScalarEnd(key, PositionOf(key), flow));
            if (colon == std::string::npos || m_text[colon] != ':')
            {
                throw CannotEdit("no colon");
            }
            return colon + 1;
        }

        std::string EditNode(const YAML::Node &before, const YAML::Node &after, size_t begin, size_t end) const
        {
            const size_t start = PositionOf(before);
            if (start < begin || start >= end)
            {
                throw CannotEdit("an alias");
            }
            if (before.IsScalar() || m_text[start] == '{' || m_text[start] == '[')
            {
                if (IsBlock(after) && (before.IsScalar() || before.size() == 0))
                {
                    throw CannotEdit("a value becomes a block");
                }
                return Text(begin, start) + EditInline(before, after, false) + Text(ValueEnd(before, false), end);
            }
            if (before.IsMap() && after.IsMap())
            {
                return EditMap(before, after, begin, end);
            }
            if (before.IsSequence() && after.IsSequence())
            {
                return EditList(before, after, begin, end);
            }
            throw CannotEdit("a different kind of value");
        }

        /// A single value or { } or [ ]. flow: it is inside such brackets itself.
        std::string EditInline(const YAML::Node &before, const YAML::Node &after, bool flow) const
        {
            const size_t start = PositionOf(before);
            if (!CustomTag(before).empty() || !CustomTag(after).empty())
            {
                throw CannotEdit("a tag");
            }
            if (before.IsScalar() && !after.IsMap() && !after.IsSequence())
            {
                ScalarEnd(before, start, flow);
                const char first = m_text[start];
                return ScalarText(after, first == '"' || first == '\'' ? first : '\0', flow);
            }
            if (before.IsScalar() || before.Type() != after.Type())
            {
                return FlowText(after);
            }
            // Entries with the place of their key (if any), value and end.
            struct Entry
            {
                size_t begin, value, end;
                YAML::Node before;
            };
            std::vector<Entry> entries;
            std::vector<Piece> pieces;
            const auto add = [&](size_t begin, const YAML::Node &value)
            {
                const size_t position = PositionOf(value);
                if (value.IsNull() || position < begin || (!entries.empty() && begin < entries.back().end))
                {
                    throw CannotEdit("an alias or empty value");
                }
                entries.push_back({begin, position, ValueEnd(value, true), value});
            };
            const auto keep = [&](size_t index, const YAML::Node &value)
            {
                const Entry &entry = entries[index];
                pieces.push_back({static_cast<int>(index), Text(entry.begin, entry.value) +
                    (Same(entry.before, value) ? Text(entry.value, entry.end) : EditInline(entry.before, value, true))});
            };
            if (before.IsMap())
            {
                for (const auto &entry : before)
                {
                    ColonEnd(entry.first, true);
                    add(PositionOf(entry.first), entry.second);
                    if (const YAML::Node value = after[entry.first.Scalar()])
                    {
                        keep(entries.size() - 1, value);
                    }
                }
                for (const auto &entry : after)
                {
                    if (!before[entry.first.Scalar()])
                    {
                        pieces.push_back({-1, ScalarText(entry.first, 0, true) + ": " + FlowText(entry.second)});
                    }
                }
            }
            else
            {
                for (const auto &item : before)
                {
                    add(PositionOf(item), item);
                }
                const auto matches = MatchItems(before, after);
                for (size_t i = 0; i < matches.size(); ++i)
                {
                    if (matches[i] >= 0)
                    {
                        keep(static_cast<size_t>(matches[i]), after[i]);
                    }
                    else
                    {
                        pieces.push_back({-1, FlowText(after[i])});
                    }
                }
            }
            const size_t end = BracketEnd(start);
            if (entries.empty() || pieces.empty())
            {
                return FlowText(after);
            }
            bool inPlace = pieces.size() >= entries.size();
            for (size_t i = 0; inPlace && i < pieces.size(); ++i)
            {
                inPlace = pieces[i].from == (i < entries.size() ? static_cast<int>(i) : -1);
            }
            std::string text = Text(start, entries.front().begin);
            for (size_t i = 0; i < pieces.size(); ++i)
            {
                if (i > 0)
                {
                    text += inPlace && i < entries.size() ? Text(entries[i - 1].end, entries[i].begin) : ", ";
                }
                text += pieces[i].text;
            }
            return text + Text(entries.back().end, end);
        }

        /// Finds the lines that belong to each entry, given where the entries start.
        Block SplitBlock(std::vector<size_t> starts, size_t begin, size_t end) const
        {
            Block block;
            block.column = starts.front() - m_lines[LineOf(starts.front())];
            block.sharesLine = starts.front() == begin;
            block.starts = std::move(starts);
            for (size_t i = 0; i <= block.starts.size(); ++i)
            {
                const bool last = i == block.starts.size();
                if (i == 0 && block.sharesLine)
                {
                    block.leads.emplace_back();
                    continue;
                }
                const size_t line = last ? LineOf(end) + (end == m_lines[LineOf(end)] ? 0 : 1) : LineOf(block.starts[i]);
                if (!last && (block.starts[i] < begin || block.starts[i] >= end ||
                              m_lines[line] + block.column != block.starts[i] ||
                              m_text.find_first_not_of(' ', m_lines[line]) != block.starts[i]))
                {
                    throw CannotEdit("entries are not on lines of their own");
                }
                size_t first = i == 0 ? LineOf(begin) : line;
                if (i > 0)
                {
                    const size_t previous = LineOf(block.starts[i - 1]);
                    if (previous >= line)
                    {
                        throw CannotEdit("entries share a line");
                    }
                    while (first > previous + 1 && IsBetween(first - 1, block.column))
                    {
                        --first;
                    }
                    block.ends.push_back(first < m_lines.size() ? m_lines[first] : end);
                }
                const std::string lines = first < line ? Text(m_lines[first], last ? end : m_lines[line]) : std::string();
                if (last)
                {
                    block.tail = lines;
                }
                else
                {
                    block.leads.push_back(lines);
                }
            }
            return block;
        }

        std::string EditMap(const YAML::Node &before, const YAML::Node &after, size_t begin, size_t end) const
        {
            std::vector<size_t> starts;
            for (const auto &entry : before)
            {
                starts.push_back(PositionOf(entry.first));
            }
            if (starts.empty() || starts.front() != PositionOf(before))
            {
                throw CannotEdit("not a plain block");
            }
            const Block block = SplitBlock(std::move(starts), begin, end);
            std::vector<Piece> pieces;
            size_t index = 0;
            for (const auto &entry : before)
            {
                if (const YAML::Node value = after[entry.first.Scalar()])
                {
                    pieces.push_back({static_cast<int>(index),
                                      EditMapEntry(entry.first, entry.second, value, block.starts[index],
                                                   block.ends[index], block.column)});
                }
                ++index;
            }
            for (const auto &entry : after)
            {
                if (!before[entry.first.Scalar()])
                {
                    pieces.push_back({-1, ScalarText(entry.first) + ":" + ValueText(entry.second, block.column)});
                }
            }
            return Assemble(block, pieces);
        }

        std::string EditMapEntry(const YAML::Node &key, const YAML::Node &before, const YAML::Node &after,
                                 size_t begin, size_t end, size_t column) const
        {
            if (Same(before, after))
            {
                return Text(begin, end);
            }
            const size_t colon = ColonEnd(key);
            try
            {
                if (!before.IsNull())
                {
                    const size_t value = PositionOf(before);
                    const size_t region = value < LineEnd(colon) ? value : NextLine(colon);
                    if (value > colon && region < end)
                    {
                        return Text(begin, region) + EditNode(before, after, region, end);
                    }
                }
            }
            catch (const CannotEdit &)
            {
                // Written anew below.
            }
            std::string comment = CommentAt(colon);
            std::string rest;
            if (before.IsNull())
            {
                rest = Text(NextLine(colon), end);
            }
            else if (const size_t value = PositionOf(before);
                     value > colon && value < end && (before.IsScalar() || m_text[value] == '{' || m_text[value] == '['))
            {
                try
                {
                    const size_t valueEnd = ValueEnd(before, false);
                    comment += CommentAt(valueEnd);
                    rest = Text(NextLine(valueEnd), end);
                }
                catch (const CannotEdit &)
                {
                    // Text over several lines goes as a whole.
                }
            }
            return Text(begin, colon) + ValueText(after, column, comment) + rest;
        }

        std::string EditList(const YAML::Node &before, const YAML::Node &after, size_t begin, size_t end) const
        {
            const size_t first = PositionOf(before);
            const size_t column = first - m_lines[LineOf(first)];
            std::vector<size_t> starts{first};
            for (size_t line = LineOf(first) + 1; line < m_lines.size() && m_lines[line] < end; ++line)
            {
                const size_t dash = m_text.find_first_not_of(' ', m_lines[line]);
                if (dash == m_lines[line] + column && m_text[dash] == '-' && dash + 1 < m_text.size() &&
                    (m_text[dash + 1] == ' ' || m_text[dash + 1] == '\n'))
                {
                    starts.push_back(dash);
                }
            }
            if (m_text[first] != '-' || starts.size() != before.size())
            {
                throw CannotEdit("not a plain list");
            }
            const Block block = SplitBlock(std::move(starts), begin, end);
            const auto matches = MatchItems(before, after);
            std::vector<Piece> pieces;
            for (size_t i = 0; i < matches.size(); ++i)
            {
                const auto old = static_cast<size_t>(std::max(matches[i], 0));
                pieces.push_back({matches[i], matches[i] < 0 ? ItemText(after[i], column)
                                                             : EditListItem(before[old], after[i], block.starts[old],
                                                                            block.ends[old], column)});
            }
            return Assemble(block, pieces);
        }

        std::string EditListItem(const YAML::Node &before, const YAML::Node &after, size_t begin, size_t end,
                                 size_t column) const
        {
            if (Same(before, after))
            {
                return Text(begin, end);
            }
            try
            {
                const size_t value = PositionOf(before);
                const size_t region = value < LineEnd(begin) ? value : NextLine(begin);
                if (!before.IsNull() && value > begin && region < end)
                {
                    return Text(begin, region) + EditNode(before, after, region, end);
                }
            }
            catch (const CannotEdit &)
            {
                // Written anew below.
            }
            return ItemText(after, column);
        }

        static std::string Assemble(const Block &block, const std::vector<Piece> &pieces)
        {
            if (pieces.empty())
            {
                throw CannotEdit("nothing left of a block");
            }
            const std::string indent(block.column, ' ');
            const bool spaced = block.leads.size() > 1 && std::all_of(block.leads.begin() + 1, block.leads.end(), StartsBlank);
            std::vector<bool> kept(block.leads.size(), false);
            for (const auto &piece : pieces)
            {
                if (piece.from >= 0)
                {
                    kept[static_cast<size_t>(piece.from)] = true;
                }
            }
            // Comments near a removed entry that aren't its own move on to what followed it.
            auto leads = block.leads;
            std::string tail = block.tail;
            for (size_t i = leads.size(); i-- > 0;)
            {
                if (!kept[i])
                {
                    std::string &next = i + 1 < leads.size() ? leads[i + 1] : tail;
                    next = Join(LinesNotOwned(leads[i], block.column), next);
                }
            }
            std::string text;
            for (size_t i = 0; i < pieces.size(); ++i)
            {
                const int from = pieces[i].from;
                std::string lead = from < 0 ? std::string() : leads[static_cast<size_t>(from)];
                if (i == 0 && from != 0)
                {
                    lead = WithoutLeadingBlanks(lead);
                }
                else if (i > 0 && from <= 0 && spaced && !StartsBlank(lead))
                {
                    lead = "\n" + lead;
                }
                std::string lines = lead + indent + pieces[i].text;
                if (i == 0 && block.sharesLine)
                {
                    lines.erase(0, lines.find_first_not_of(' '));
                }
                text += lines;
            }
            return text + tail;
        }

        const std::string &m_text;
        std::vector<size_t> m_lines;
    };
}

bool YamlText::SameData(const YAML::Node &a, const YAML::Node &b)
{
    return Same(a, b);
}

std::optional<std::string> YamlText::Update(const std::string &source, const YAML::Node &wanted)
{
    try
    {
        if (Same(YAML::Load(source), wanted))
        {
            return source;
        }
        // Work on plain text with \n; put a byte order mark and Windows line ends back at the end.
        const std::string byteOrderMark = source.compare(0, 3, "\xEF\xBB\xBF") == 0 ? source.substr(0, 3) : std::string();
        std::string text = source.substr(byteOrderMark.size());
        const auto lineEnds = std::count(text.begin(), text.end(), '\n');
        bool windows = lineEnds > 0;
        for (size_t i = text.find('\n'); windows && i != std::string::npos; i = text.find('\n', i + 1))
        {
            windows = i > 0 && text[i - 1] == '\r';
        }
        if (windows)
        {
            text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
        }
        if (text.empty() || text.back() != '\n')
        {
            text += '\n';
        }
        const std::string edited = TextEditor(text).Edit(YAML::Load(text), wanted);
        std::string result = byteOrderMark;
        for (const char character : edited)
        {
            result += windows && character == '\n' ? "\r\n" : std::string(1, character);
        }
        if (Same(YAML::Load(result), wanted))
        {
            return result;
        }
    }
    catch (const std::exception &)
    {
        // Not something this can edit.
    }
    return std::nullopt;
}
