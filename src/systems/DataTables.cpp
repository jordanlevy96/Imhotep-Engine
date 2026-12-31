/** @file DataTables.cpp Reads a game's data tables and finds what is wrong with them. */
#include "systems/DataTables.h"

#include "systems/SpriteSettings.h"
#include "util/SourceText.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <tuple>

namespace
{
    using Type = DataColumn::Type;

    constexpr std::pair<const char *, Type> TypeNames[] = {
        {"text", Type::Text}, {"number", Type::Number}, {"boolean", Type::Boolean}, {"choice", Type::Choice},
        {"color", Type::Color}, {"picture", Type::Picture}, {"reference", Type::Reference},
        {"references", Type::References}, {"amounts", Type::Amounts}, {"pair", Type::Pair}};

    const std::vector<std::string> ColumnFields = {"type", "label", "hint", "group", "options", "table", "min", "max",
                                                   "digits", "optional", "unique", "default", "when"};

    int LineOf(const YAML::Node &node)
    {
        return node.IsDefined() ? node.Mark().line + 1 : 0;
    }

    /// Unlike node[key], safe on whatever the file has there
    YAML::Node At(const YAML::Node &node, const std::string &key)
    {
        if (node.IsDefined() && node.IsMap())
        {
            for (const auto &entry : node)
            {
                if (entry.first.IsScalar() && entry.first.Scalar() == key)
                {
                    return entry.second;
                }
            }
        }
        return YAML::Node(YAML::NodeType::Undefined);
    }

    bool HasValue(const YAML::Node &node)
    {
        return node.IsDefined() && !node.IsNull();
    }

    std::string Quoted(const std::string &text) { return "'" + text + "'"; }

    std::string Written(double number)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.10g", number);
        return text;
    }

    std::string Join(const std::vector<std::string> &parts)
    {
        std::string text;
        for (const std::string &part : parts)
        {
            text += (text.empty() ? "" : ", ") + part;
        }
        return text;
    }

    /// How many letters to change, add or take away to get from one to the other
    size_t Distance(const std::string &a, const std::string &b)
    {
        std::vector<size_t> row(b.size() + 1);
        for (size_t i = 0; i <= b.size(); ++i)
        {
            row[i] = i;
        }
        for (size_t i = 1; i <= a.size(); ++i)
        {
            size_t corner = row[0]++;
            for (size_t j = 1; j <= b.size(); ++j)
            {
                const size_t change = corner + (std::tolower(static_cast<unsigned char>(a[i - 1])) != std::tolower(static_cast<unsigned char>(b[j - 1])));
                corner = row[j];
                row[j] = std::min({row[j] + 1, row[j - 1] + 1, change});
            }
        }
        return row.back();
    }

    /// " Did you mean 'chest'?" for a word that is nearly one of these, or else what there is
    std::string Suggest(const std::string &word, const std::vector<std::string> &known)
    {
        constexpr size_t mostListed = 12;
        const auto nearest = std::min_element(known.begin(), known.end(), [&](const std::string &a, const std::string &b)
                                              { return Distance(word, a) < Distance(word, b); });
        if (nearest != known.end() && Distance(word, *nearest) <= (word.size() < 4 ? 1u : 2u))
        {
            return ". Did you mean " + Quoted(*nearest) + "?";
        }
        return known.empty() || known.size() > mostListed ? "" : ". There is " + Join(known);
    }

    std::optional<double> ToNumber(const YAML::Node &node)
    {
        double number = 0.0;
        if (!node.IsScalar() || !YAML::convert<double>::decode(node, number) || !std::isfinite(number))
        {
            return std::nullopt;
        }
        return number;
    }

    /// Why this can't be a number of the column, or empty
    std::string FindNumberMistake(const DataColumn &column, const YAML::Node &value)
    {
        const auto number = ToNumber(value);
        const std::string what = column.digits == 0 ? "a whole number" : "a number";
        if (!number || (column.digits == 0 && *number != std::floor(*number)))
        {
            return "must be " + what + (value.IsScalar() ? ", not " + Quoted(value.Scalar()) : "");
        }
        if ((column.min && *number < *column.min) || (column.max && *number > *column.max))
        {
            const std::string range = column.min && column.max ? "from " + Written(*column.min) + " to " + Written(*column.max)
                                      : column.min             ? "at least " + Written(*column.min)
                                                               : "at most " + Written(*column.max);
            return "must be " + range + ", not " + value.Scalar();
        }
        return "";
    }

    /// Reads one table's file, and then checks all of them
    class Checker
    {
    public:
        Checker(const ResourceFolders &resources, std::vector<DataTable> &tables, std::vector<TableMistake> &mistakes)
            : m_resources(resources), m_tables(tables), m_mistakes(mistakes)
        {
        }

        void Read(DataTable &table, const std::string &file)
        {
            m_file = file;
            m_table = table.name;
            try
            {
                table.document = YAML::Load(SourceText::Read(table.path));
            }
            catch (const YAML::Exception &error)
            {
                Add(error.mark.is_null() ? 0 : error.mark.line + 1, "", "", "can't be read: " + error.msg);
                return;
            }
            catch (const std::exception &error)
            {
                Add(0, "", "", error.what());
                return;
            }
            if (!table.document.IsMap())
            {
                Add(1, "", "", "needs columns: and rows:");
                return;
            }
            for (const auto &entry : table.document)
            {
                if (entry.first.Scalar() != "columns" && entry.first.Scalar() != "rows")
                {
                    Add(LineOf(entry.first), "", "", "has no part " + Quoted(entry.first.Scalar()) + ", only columns and rows");
                }
            }
            const YAML::Node columns = At(table.document, "columns");
            if (!HasValue(columns) || !columns.IsMap())
            {
                Add(columns.IsDefined() ? LineOf(columns) : 1, "", "", "needs columns:, with a type for each");
                return;
            }
            for (const auto &entry : columns)
            {
                ReadColumn(table, entry.first, entry.second);
            }
        }

        void CheckAll(const std::vector<std::string> &files)
        {
            for (size_t i = 0; i < m_tables.size(); ++i)
            {
                m_file = files[i];
                m_table = m_tables[i].name;
                CheckColumns(m_tables[i]);
                CheckRows(m_tables[i]);
            }
        }

    private:
        void Add(int line, const std::string &row, const std::string &column, const std::string &text)
        {
            m_mistakes.push_back({m_file, line, m_table, row, column, text});
        }

        void ReadColumn(DataTable &table, const YAML::Node &key, const YAML::Node &fields)
        {
            DataColumn column;
            column.name = key.Scalar();
            column.line = LineOf(key);
            const auto wrong = [&](const YAML::Node &at, const std::string &text)
            {
                Add(at.IsDefined() ? LineOf(at) : column.line, "", column.name, text);
            };
            const bool isName = !column.name.empty() && !std::isdigit(static_cast<unsigned char>(column.name[0])) &&
                                std::all_of(column.name.begin(), column.name.end(),
                                            [](unsigned char c) { return std::isalnum(c) || c == '_'; });
            if (!isName || column.name == DataTable::Name)
            {
                wrong(key, column.name == DataTable::Name ? "is there already: every row has one"
                                                          : "can't be a column's name. Use letters, numbers and _");
                return;
            }
            if (table.Find(column.name))
            {
                wrong(key, "is there twice");
                return;
            }
            const bool isShort = fields.IsScalar();
            if (!isShort && !fields.IsMap())
            {
                wrong(key, "needs a type, such as text or number");
                return;
            }
            const YAML::Node type = isShort ? fields : At(fields, "type");
            const std::string typeName = type.IsDefined() && type.IsScalar() ? type.Scalar() : "";
            const auto known = std::find_if(std::begin(TypeNames), std::end(TypeNames),
                                            [&](const auto &entry) { return typeName == entry.first; });
            if (known == std::end(TypeNames))
            {
                std::vector<std::string> names;
                for (const auto &entry : TypeNames)
                {
                    names.push_back(entry.first);
                }
                wrong(type, typeName.empty() ? "needs a type: " + Join(names)
                                             : "has a type that doesn't exist, " + Quoted(typeName) + Suggest(typeName, names));
                return;
            }
            column.type = known->second;
            column.label = column.name;
            column.group = column.type == Type::Picture ? "Picture" : "Values";
            if (!isShort)
            {
                ReadFields(column, fields, wrong);
            }
            table.columns.push_back(column);
        }

        template <typename Wrong> void ReadFields(DataColumn &column, const YAML::Node &fields, const Wrong &wrong)
        {
            for (const auto &entry : fields)
            {
                const std::string field = entry.first.Scalar();
                if (std::find(ColumnFields.begin(), ColumnFields.end(), field) == ColumnFields.end())
                {
                    wrong(entry.first, "can't have " + Quoted(field) + Suggest(field, ColumnFields));
                }
            }
            const auto text = [&](const char *field, std::string &value)
            {
                if (const YAML::Node node = At(fields, field); HasValue(node))
                {
                    node.IsScalar() ? void(value = node.Scalar()) : wrong(node, std::string(field) + " must be a text");
                }
            };
            const auto flag = [&](const char *field, bool &value)
            {
                if (const YAML::Node node = At(fields, field); node.IsDefined() && !(node.IsScalar() && YAML::convert<bool>::decode(node, value)))
                {
                    wrong(node, std::string(field) + " must be true or false");
                }
            };
            const auto number = [&](const char *field) -> std::optional<double>
            {
                const YAML::Node node = At(fields, field);
                const auto value = node.IsDefined() ? ToNumber(node) : std::nullopt;
                if (node.IsDefined() && !value)
                {
                    wrong(node, std::string(field) + " must be a number");
                }
                return value;
            };
            text("label", column.label);
            text("hint", column.hint);
            text("group", column.group);
            text("table", column.table);
            flag("optional", column.optional);
            flag("unique", column.unique);
            column.min = number("min");
            column.max = number("max");
            // What is counted comes in whole pieces, unless the column says otherwise.
            column.digits = static_cast<int>(std::clamp(number("digits").value_or(column.type == Type::Amounts ? 0.0 : 2.0), 0.0, 6.0));
            if (column.type == Type::Amounts && !column.min)
            {
                column.min = 0.0;
            }
            if (column.min && column.max && *column.min > *column.max)
            {
                wrong(At(fields, "min"), "has a min above its max");
            }
            column.initial.reset(At(fields, "default"));

            const YAML::Node options = At(fields, "options");
            for (size_t i = 0; options.IsDefined() && options.IsSequence() && i < options.size(); ++i)
            {
                const YAML::Node option = options[i];
                const YAML::Node value = option.IsMap() ? At(option, "value") : option;
                if (!HasValue(value) || !value.IsScalar())
                {
                    wrong(option, "has an option without a value");
                    continue;
                }
                const YAML::Node label = At(option, "label");
                column.options.emplace_back(value.Scalar(), label.IsDefined() && label.IsScalar() ? label.Scalar() : value.Scalar());
            }
            if (column.type == Type::Choice && column.options.empty())
            {
                wrong(options, "needs options, such as [small, large]");
            }
            if (column.IsReference() && column.table.empty())
            {
                wrong(At(fields, "table"), "needs a table: the one its names are in");
            }

            const YAML::Node when = At(fields, "when");
            if (!when.IsDefined())
            {
                return;
            }
            if (!when.IsMap() || when.size() != 1)
            {
                wrong(when, "needs one column in when, such as when: { kind: chest }");
                return;
            }
            column.when = when.begin()->first.Scalar();
            const YAML::Node values = when.begin()->second;
            if (values.IsScalar())
            {
                column.whenValues.push_back(values.Scalar());
            }
            for (size_t i = 0; values.IsSequence() && i < values.size(); ++i)
            {
                column.whenValues.push_back(values[i].IsScalar() ? values[i].Scalar() : "");
            }
        }

        const DataTable *FindTable(const std::string &name) const
        {
            const auto found = std::find_if(m_tables.begin(), m_tables.end(), [&](const DataTable &table) { return table.name == name; });
            return found == m_tables.end() ? nullptr : &*found;
        }

        const std::vector<std::string> &NamesIn(const std::string &table)
        {
            const auto [found, first] = m_names.try_emplace(table);
            if (const DataTable *other = first ? FindTable(table) : nullptr)
            {
                for (const YAML::Node &row : other->GetRows())
                {
                    found->second.push_back(DataTable::NameOf(row));
                }
            }
            return found->second;
        }

        void CheckColumns(const DataTable &table)
        {
            for (size_t i = 0; i < table.columns.size(); ++i)
            {
                const DataColumn &column = table.columns[i];
                if (column.IsReference() && !column.table.empty() && !FindTable(column.table))
                {
                    std::vector<std::string> names;
                    for (const DataTable &other : m_tables)
                    {
                        names.push_back(other.name);
                    }
                    Add(column.line, "", column.name, "there is no table " + Quoted(column.table) + Suggest(column.table, names));
                }
                if (!column.when.empty())
                {
                    // Only what comes before it, so that no two columns wait for each other.
                    const DataColumn *other = table.Find(column.when);
                    if (!other || other >= table.Find(column.name) || (other->type != Type::Choice && other->type != Type::Boolean))
                    {
                        Add(column.line, "", column.name, "when needs a choice or boolean column above it, not " + Quoted(column.when));
                    }
                    else if (other->type == Type::Choice)
                    {
                        for (const std::string &value : column.whenValues)
                        {
                            CheckOption(*other, value, column.line, "", column.name);
                        }
                    }
                }
                if (HasValue(column.initial))
                {
                    CheckValue(column, column.initial, "", column.name);
                }
            }
        }

        void CheckOption(const DataColumn &choice, const std::string &value, int line, const std::string &row, const std::string &column)
        {
            std::vector<std::string> known;
            for (const auto &option : choice.options)
            {
                known.push_back(option.first);
            }
            if (std::find(known.begin(), known.end(), value) == known.end())
            {
                Add(line, row, column, "can't be " + Quoted(value) + Suggest(value, known));
            }
        }

        void CheckRows(const DataTable &table)
        {
            const YAML::Node rows = At(table.document, "rows");
            if (!HasValue(rows))
            {
                return; // A new table has none yet.
            }
            if (!rows.IsSequence())
            {
                Add(LineOf(rows), "", "", "rows must be a list, where each starts with - name:");
                return;
            }
            std::set<std::string> names;
            std::map<std::string, std::map<std::string, std::string>> unique; ///< By column: values, and the row that has each
            for (size_t i = 0; i < rows.size(); ++i)
            {
                const YAML::Node row = rows[i];
                const std::string name = DataTable::NameOf(row);
                const std::string mistake = !row.IsMap() ? "must be a list of fields, starting with name:"
                                            : name.empty() ? "has no name" : DataTables::FindNameMistake(name);
                if (!mistake.empty())
                {
                    Add(LineOf(row), name.empty() ? "row " + std::to_string(i + 1) : name, "", mistake);
                    continue;
                }
                if (!names.insert(name).second)
                {
                    Add(LineOf(row), name, "", "there are two rows with this name");
                }
                CheckRow(table, row, name);
                for (const DataColumn &column : table.columns)
                {
                    const YAML::Node value = table.GetValue(column, row);
                    if (!column.unique || !HasValue(value) || !value.IsScalar())
                    {
                        continue;
                    }
                    const auto [other, first] = unique[column.name].try_emplace(value.Scalar(), name);
                    if (!first)
                    {
                        Add(LineOf(At(row, column.name).IsDefined() ? value : row), name, column.name,
                            Quoted(value.Scalar()) + " is taken: " + other->second + " has it too");
                    }
                }
            }
        }

        void CheckRow(const DataTable &table, const YAML::Node &row, const std::string &name)
        {
            std::set<std::string> seen;
            for (const auto &entry : row)
            {
                const std::string field = entry.first.IsScalar() ? entry.first.Scalar() : "";
                if (!seen.insert(field).second)
                {
                    Add(LineOf(entry.first), name, field, "is there twice");
                    continue;
                }
                if (field == DataTable::Name)
                {
                    continue;
                }
                const DataColumn *column = table.Find(field);
                if (!column)
                {
                    std::vector<std::string> known;
                    for (const DataColumn &other : table.columns)
                    {
                        known.push_back(other.name);
                    }
                    Add(LineOf(entry.first), name, field, "there is no such column" + Suggest(field, known));
                }
                else if (!table.Applies(*column, row))
                {
                    Add(LineOf(entry.first), name, field, "is only for rows whose " + column->when + " is " + Join(column->whenValues));
                }
                else if (HasValue(entry.second))
                {
                    CheckValue(*column, entry.second, name, field);
                }
            }
            for (const DataColumn &column : table.columns)
            {
                if (!column.optional && table.Applies(column, row) && !HasValue(table.GetValue(column, row)))
                {
                    const YAML::Node empty = At(row, column.name); // The key with nothing after it
                    Add(LineOf(empty.IsDefined() ? empty : row), name, column.name, "is missing");
                }
            }
        }

        void CheckReference(const DataColumn &column, const YAML::Node &value, const std::string &row, const std::string &name)
        {
            if (!FindTable(column.table))
            {
                return; // Said once, for the column
            }
            if (!value.IsScalar())
            {
                Add(LineOf(value), row, name, "must be a name in " + column.table);
                return;
            }
            const auto &known = NamesIn(column.table);
            if (std::find(known.begin(), known.end(), value.Scalar()) == known.end())
            {
                Add(LineOf(value), row, name, column.table + " has no " + Quoted(value.Scalar()) + Suggest(value.Scalar(), known));
            }
        }

        void CheckValue(const DataColumn &column, const YAML::Node &value, const std::string &row, const std::string &name)
        {
            const auto wrong = [&](const std::string &text) { Add(LineOf(value), row, name, text); };
            switch (column.type)
            {
            case Type::Text:
                if (!value.IsScalar())
                {
                    wrong("must be a text");
                }
                break;
            case Type::Number:
                if (const std::string mistake = FindNumberMistake(column, value); !mistake.empty())
                {
                    wrong(mistake);
                }
                break;
            case Type::Boolean:
                if (bool flag = false; !value.IsScalar() || !YAML::convert<bool>::decode(value, flag))
                {
                    wrong("must be true or false");
                }
                break;
            case Type::Choice:
                value.IsScalar() ? CheckOption(column, value.Scalar(), LineOf(value), row, name) : wrong("must be one of its options");
                break;
            case Type::Color:
                if (!value.IsScalar() || !DataTables::ReadColor(value.Scalar()))
                {
                    wrong("must be a color such as \"#33aa55\", in quotes"); // Without them the # starts a comment.
                }
                break;
            case Type::Picture:
                CheckPicture(value, row, name);
                break;
            case Type::Reference:
                CheckReference(column, value, row, name);
                break;
            case Type::References:
                if (!value.IsSequence())
                {
                    wrong("must be a list of names in " + column.table + ", such as [first, second]");
                    break;
                }
                for (size_t i = 0; i < value.size(); ++i)
                {
                    CheckReference(column, value[i], row, name);
                }
                break;
            case Type::Amounts:
                if (!value.IsMap())
                {
                    wrong("must say how many of each, such as { first: 2, second: 1 }");
                    break;
                }
                for (const auto &entry : value)
                {
                    CheckReference(column, entry.first, row, name);
                    if (const std::string mistake = FindNumberMistake(column, entry.second); !mistake.empty())
                    {
                        Add(LineOf(entry.first), row, name, entry.first.Scalar() + " " + mistake);
                    }
                }
                break;
            case Type::Pair:
                if (!value.IsSequence() || value.size() != 2)
                {
                    wrong("must be two numbers, such as [2, 1]");
                    break;
                }
                for (size_t i = 0; i < 2; ++i)
                {
                    if (const std::string mistake = FindNumberMistake(column, value[i]); !mistake.empty())
                    {
                        wrong((i == 0 ? "the first " : "the second ") + mistake);
                    }
                }
                break;
            }
        }

        void CheckPicture(const YAML::Node &value, const std::string &row, const std::string &name)
        {
            std::string file = value.IsScalar() ? value.Scalar() : "";
            if (!value.IsScalar())
            {
                try
                {
                    file = SpriteSettings::Read(value).picture;
                }
                catch (const YAML::Exception &error)
                {
                    Add(error.mark.is_null() ? LineOf(value) : error.mark.line + 1, row, name, error.msg);
                    return;
                }
            }
            std::error_code error;
            if (!std::filesystem::is_regular_file(m_resources.Find(file), error))
            {
                Add(LineOf(value), row, name, "there is no file " + Quoted(file));
            }
        }

        const ResourceFolders &m_resources;
        std::vector<DataTable> &m_tables;
        std::vector<TableMistake> &m_mistakes;
        std::map<std::string, std::vector<std::string>> m_names; ///< Of the rows, by table
        std::string m_file;
        std::string m_table;
    };
}

const char *DataColumn::NameOf(Type type)
{
    const auto known = std::find_if(std::begin(TypeNames), std::end(TypeNames), [&](const auto &entry) { return entry.second == type; });
    return known == std::end(TypeNames) ? "" : known->first;
}

std::string TableMistake::Where() const
{
    return table + (row.empty() ? "" : ", " + row) + (column.empty() ? "" : ", " + column);
}

std::string TableMistake::Describe() const
{
    return file + (line > 0 ? ":" + std::to_string(line) : "") + ": " + Where() + ": " + text;
}

const DataColumn *DataTable::Find(const std::string &column) const
{
    const auto found = std::find_if(columns.begin(), columns.end(), [&](const DataColumn &other) { return other.name == column; });
    return found == columns.end() ? nullptr : &*found;
}

std::string DataTable::NameOf(const YAML::Node &row)
{
    const YAML::Node name = At(row, Name);
    return HasValue(name) && name.IsScalar() ? name.Scalar() : "";
}

std::vector<YAML::Node> DataTable::GetRows() const
{
    std::vector<YAML::Node> found;
    const YAML::Node rows = At(document, "rows");
    for (size_t i = 0; HasValue(rows) && rows.IsSequence() && i < rows.size(); ++i)
    {
        if (const YAML::Node row = rows[i]; !NameOf(row).empty())
        {
            found.push_back(row);
        }
    }
    return found;
}

YAML::Node DataTable::GetRow(const std::string &row) const
{
    for (const YAML::Node &other : GetRows())
    {
        if (NameOf(other) == row)
        {
            return other;
        }
    }
    return YAML::Node(YAML::NodeType::Undefined);
}

bool DataTable::Applies(const DataColumn &column, const YAML::Node &row) const
{
    if (column.when.empty())
    {
        return true;
    }
    const DataColumn *other = Find(column.when);
    if (!other || other >= Find(column.name))
    {
        return true; // A mistake of the column. Its rows are not to blame.
    }
    const YAML::Node value = GetValue(*other, row);
    if (!HasValue(value) || !value.IsScalar())
    {
        return false;
    }
    bool is = false;
    bool wanted = false;
    return std::any_of(column.whenValues.begin(), column.whenValues.end(), [&](const std::string &text)
    {
        // There are several ways to write true.
        return other->type == Type::Boolean ? YAML::convert<bool>::decode(value, is) && YAML::convert<bool>::decode(YAML::Node(text), wanted) && is == wanted
                                            : value.Scalar() == text;
    });
}

YAML::Node DataTable::GetValue(const DataColumn &column, const YAML::Node &row) const
{
    if (!Applies(column, row))
    {
        return YAML::Node(YAML::NodeType::Undefined);
    }
    const YAML::Node value = At(row, column.name);
    return HasValue(value) ? value : HasValue(column.initial) ? column.initial : YAML::Node(YAML::NodeType::Undefined);
}

DataTables DataTables::Load(const ResourceFolders &resources, const std::string &folder)
{
    DataTables tables;
    if (folder.empty())
    {
        return tables;
    }
    Checker checker(resources, tables.m_tables, tables.m_mistakes);
    std::vector<std::string> files;
    for (const std::string &name : resources.List(folder, Extension))
    {
        files.push_back(folder + "/" + name + Extension);
        DataTable table;
        table.name = name;
        table.path = resources.Find(files.back());
        checker.Read(table, files.back());
        tables.m_tables.push_back(std::move(table));
    }
    checker.CheckAll(files);
    std::stable_sort(tables.m_mistakes.begin(), tables.m_mistakes.end(), [](const TableMistake &a, const TableMistake &b)
                     { return std::tie(a.file, a.line) < std::tie(b.file, b.line); });
    return tables;
}

const DataTable *DataTables::Find(const std::string &name) const
{
    const auto found = std::find_if(m_tables.begin(), m_tables.end(), [&](const DataTable &table) { return table.name == name; });
    return found == m_tables.end() ? nullptr : &*found;
}

std::vector<std::pair<std::string, std::string>> DataTables::GetUsers(const std::string &table, const std::string &row) const
{
    std::vector<std::pair<std::string, std::string>> users;
    for (const DataTable &other : m_tables)
    {
        for (const YAML::Node &user : other.GetRows())
        {
            const bool uses = std::any_of(other.columns.begin(), other.columns.end(), [&](const DataColumn &column)
            {
                const YAML::Node value = column.IsReference() && column.table == table ? At(user, column.name) : YAML::Node();
                if (value.IsScalar())
                {
                    return value.Scalar() == row;
                }
                return std::any_of(value.begin(), value.end(), [&](const auto &entry)
                                   { return value.IsMap() ? entry.first.Scalar() == row : entry.IsScalar() && entry.Scalar() == row; });
            });
            if (uses)
            {
                users.emplace_back(other.name, DataTable::NameOf(user));
            }
        }
    }
    return users;
}

std::string DataTables::FindNameMistake(const std::string &name)
{
    if (name.empty() || std::isspace(static_cast<unsigned char>(name.front())) || std::isspace(static_cast<unsigned char>(name.back())))
    {
        return "needs a name without spaces around it";
    }
    const bool isPlain = std::none_of(name.begin(), name.end(), [](unsigned char c)
                                      { return std::iscntrl(c) || std::string(",/=\"'{}[]<>&#:").find(static_cast<char>(c)) != std::string::npos; });
    const bool isNumber = std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isdigit(c); });
    return isPlain && !isNumber ? "" : "can't be a name. Use letters, with numbers, spaces, - and _ if you like";
}

std::optional<glm::vec4> DataTables::ReadColor(const std::string &text)
{
    if ((text.size() != 7 && text.size() != 9) || text[0] != '#' ||
        !std::all_of(text.begin() + 1, text.end(), [](unsigned char c) { return std::isxdigit(c); }))
    {
        return std::nullopt;
    }
    glm::vec4 color(1.0f);
    for (size_t i = 0; 1 + i * 2 < text.size(); ++i)
    {
        color[static_cast<int>(i)] = static_cast<float>(std::strtol(text.substr(1 + i * 2, 2).c_str(), nullptr, 16)) / 255.0f;
    }
    return color;
}
