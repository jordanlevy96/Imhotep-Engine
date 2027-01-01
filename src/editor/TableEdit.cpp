/** @file TableEdit.cpp Turns rows of data tables into controls, and what those say back into YAML. */
#include "editor/TableEdit.h"

#include "editor/ColorText.h"
#include "editor/PictureSettings.h"
#include "util/SourceText.h"
#include "util/YamlText.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <list>
#include <sstream>

namespace
{
    using Type = DataColumn::Type;
    using Kind = SettingControl::Kind;
    using Names = std::vector<std::string>;
    using Rows = std::list<YAML::Node>; ///< Not a vector, which assigns nodes to move them. That writes into the document.

    /// More rows than this to refer to, and one types the name instead of picking it from buttons.
    constexpr size_t kMostButtons = 12;
    constexpr const char *kNew = "+"; ///< Behind amounts: one more of them

    bool HasValue(const YAML::Node &node)
    {
        return node.IsDefined() && !node.IsNull();
    }

    bool Contains(const Names &names, const std::string &name)
    {
        return std::find(names.begin(), names.end(), name) != names.end();
    }

    Names GetNames(const DataTable *table)
    {
        Names names;
        for (const YAML::Node &row : table ? table->GetRows() : std::vector<YAML::Node>())
        {
            names.push_back(DataTable::NameOf(row));
        }
        return names;
    }

    std::string Join(const Names &parts)
    {
        std::string text;
        for (const std::string &part : parts)
        {
            text += (text.empty() ? "" : ", ") + part;
        }
        return text;
    }

    Names Split(const std::string &text)
    {
        Names parts;
        std::istringstream stream(text);
        for (std::string part; std::getline(stream, part, ',');)
        {
            const size_t first = part.find_first_not_of(' ');
            if (first != std::string::npos)
            {
                parts.push_back(part.substr(first, part.find_last_not_of(' ') - first + 1));
            }
        }
        return parts;
    }

    bool IsTrue(const YAML::Node &value)
    {
        bool is = false;
        return value.IsScalar() && YAML::convert<bool>::decode(value, is) && is;
    }

    /// The entries of a list, or the names of a map
    Names ReadNames(const YAML::Node &value)
    {
        Names names;
        for (const auto &entry : value)
        {
            const YAML::Node &name = value.IsMap() ? entry.first : static_cast<const YAML::Node &>(entry);
            if (name.IsScalar())
            {
                names.push_back(name.Scalar());
            }
        }
        return names;
    }

    /// A picture with all its fields, also where the row gives only the file
    YAML::Node ReadPicture(const YAML::Node &value)
    {
        YAML::Node picture(YAML::NodeType::Map);
        if (value.IsDefined() && value.IsMap())
        {
            return YAML::Clone(value);
        }
        picture["picture"] = value.IsDefined() && value.IsScalar() ? value.Scalar() : "";
        return picture;
    }

    /// The same, as short as it can be written
    YAML::Node WritePicture(YAML::Node picture)
    {
        if (picture.size() == 1 && picture["picture"])
        {
            return YAML::Node(picture["picture"].Scalar());
        }
        picture.SetStyle(YAML::EmitterStyle::Flow);
        return picture;
    }

    std::string WriteColor(const std::string &text)
    {
        const auto color = ColorText::Read(text);
        if (!color)
        {
            return text;
        }
        char written[16];
        const auto part = [&](int i) { return static_cast<int>(std::lround((*color)[i] * 255.0f)); };
        part(3) == 255 ? std::snprintf(written, sizeof(written), "#%02x%02x%02x", part(0), part(1), part(2))
                       : std::snprintf(written, sizeof(written), "#%02x%02x%02x%02x", part(0), part(1), part(2), part(3));
        return written;
    }

    /// A table whose document can be changed without changing the one it came from
    class Draft
    {
    public:
        explicit Draft(const DataTable &table) : m_table(table) { m_table.document = YAML::Clone(table.document); }

        const DataTable &GetTable() const { return m_table; }
        YAML::Node GetRow(const std::string &row) const { return m_table.GetRow(row); }

        /// The rows, for SetList() to put back in another order
        Rows GetList() const
        {
            Rows list;
            for (const auto &row : m_table.document["rows"])
            {
                list.push_back(row);
            }
            return list;
        }

        void SetList(const Rows &list)
        {
            YAML::Node rows(YAML::NodeType::Sequence);
            for (const YAML::Node &row : list)
            {
                rows.push_back(row);
            }
            m_table.document["rows"] = rows;
        }

        YAML::Node GetColumns() { return m_table.document["columns"]; }

        /// Adds the file's new text to the change, or says why there is none.
        void Write(TableEdit::Change &change) const
        {
            try
            {
                const std::string before = SourceText::Read(m_table.path);
                const auto after = YamlText::Update(before, m_table.document);
                if (!after)
                {
                    change.error = "This can't be written into the file. Change it in the code below.";
                }
                else if (*after != before)
                {
                    change.files[m_table.path] = *after;
                }
            }
            catch (const std::exception &error)
            {
                change.error = error.what();
            }
        }

    private:
        DataTable m_table;
    };

    /// Place of a row in a list, or its end
    Rows::iterator PlaceOf(Rows &list, const std::string &row)
    {
        return std::find_if(list.begin(), list.end(), [&](const YAML::Node &other) { return DataTable::NameOf(other) == row; });
    }

    std::string FindFreeName(const DataTable &table, const std::string &like)
    {
        const Names names = GetNames(&table);
        std::string name = like.empty() ? "new" : like + " copy";
        for (int number = 2; Contains(names, name); ++number)
        {
            name = (like.empty() ? "new" : like + " copy") + " " + std::to_string(number);
        }
        return name;
    }

    /// Takes out what this kind of row doesn't have.
    void DropWhatDoesNotApply(const DataTable &table, YAML::Node row)
    {
        for (const DataColumn &column : table.columns)
        {
            if (row[column.name] && !table.Applies(column, row))
            {
                row.remove(column.name);
            }
        }
    }

    /// Puts one name in another's place, and keeps the order.
    YAML::Node Rename(const YAML::Node &value, const std::string &from, const std::string &to)
    {
        const auto renamed = [&](const std::string &name) { return name == from ? to : name; };
        if (value.IsScalar())
        {
            return YAML::Node(renamed(value.Scalar()));
        }
        YAML::Node result(value.IsMap() ? YAML::NodeType::Map : YAML::NodeType::Sequence);
        result.SetStyle(value.Style());
        for (const auto &entry : value)
        {
            if (value.IsMap())
            {
                result.force_insert(renamed(entry.first.Scalar()), entry.second);
            }
            else
            {
                result.push_back(renamed(entry.Scalar()));
            }
        }
        return result;
    }

    /// The controls for one row, in the order of its columns
    class RowReader
    {
    public:
        RowReader(const DataTables &tables, const DataTable &table, const YAML::Node &row) : m_tables(tables), m_table(table), m_row(row) {}

        std::vector<EditorSetting> Read()
        {
            SettingControl name;
            name.key = name.label = DataTable::Name;
            name.group = m_table.columns.empty() ? "Values" : m_table.columns.front().group;
            name.hint = "Other tables use it to refer to this row.";
            m_settings.push_back(EditorSetting::Of(name, DataTable::NameOf(m_row), false));
            for (const DataColumn &column : m_table.columns)
            {
                if (m_table.Applies(column, m_row))
                {
                    AddColumn(column);
                }
            }
            return m_settings;
        }

    private:
        SettingControl Start(const DataColumn &column, Kind kind) const
        {
            SettingControl control;
            control.kind = kind;
            control.key = column.name;
            control.label = column.label;
            control.hint = column.hint;
            control.group = column.group;
            return control;
        }

        void Add(const SettingControl &control, const std::string &value, bool canReset)
        {
            m_settings.push_back(EditorSetting::Of(control, value, canReset));
        }

        /// A slider where the column has two ends, or else a number to type
        void AddNumber(const DataColumn &column, const std::string &key, const std::string &label, const std::string &value, bool canReset)
        {
            const bool slides = column.min && column.max && *column.min < *column.max;
            SettingControl control = Start(column, slides ? Kind::Slider : Kind::Text);
            control.key = key;
            control.label = label;
            control.digits = column.digits;
            if (slides)
            {
                control.min = *column.min;
                control.max = *column.max;
            }
            Add(control, value, canReset);
        }

        /// Buttons with the names of rows, or a place to type them if there are too many
        void AddNames(const DataColumn &column, const Names &names, const std::string &value, bool several, bool canReset,
                      const std::string &key, const std::string &label)
        {
            SettingControl control = Start(column, names.size() <= kMostButtons ? Kind::Choice : Kind::Text);
            control.key = key;
            control.label = label;
            control.several = several && control.kind == Kind::Choice;
            for (const std::string &name : names)
            {
                control.options.emplace_back(name, name);
            }
            Add(control, value, canReset);
        }

        void AddColumn(const DataColumn &column)
        {
            const YAML::Node value = m_table.GetValue(column, m_row);
            const std::string text = TableEdit::GetText(column, value);
            const bool canReset = HasValue(m_row[column.name]) && (column.optional || HasValue(column.initial));
            switch (column.type)
            {
            case Type::Text:
                Add(Start(column, Kind::Text), text, canReset);
                break;
            case Type::Number:
                AddNumber(column, column.name, column.label, text, canReset);
                break;
            case Type::Boolean:
            {
                SettingControl control = Start(column, Kind::Choice);
                control.options = {{"true", "Yes"}, {"false", "No"}};
                Add(control, !HasValue(value) ? "" : IsTrue(value) ? "true" : "false", canReset);
                break;
            }
            case Type::Choice:
            {
                SettingControl control = Start(column, Kind::Choice);
                control.options = column.options;
                Add(control, text, canReset);
                break;
            }
            case Type::Color:
                Add(Start(column, Kind::Color), text, canReset);
                break;
            case Type::Picture:
                AddPicture(column, value);
                break;
            case Type::Reference:
                AddNames(column, GetNames(m_tables.Find(column.table)), text, false, canReset, column.name, column.label);
                break;
            case Type::References:
                AddNames(column, GetNames(m_tables.Find(column.table)), text, true, canReset, column.name, column.label);
                break;
            case Type::Amounts:
                AddAmounts(column, value);
                break;
            case Type::Pair:
                for (size_t i = 0; i < 2; ++i)
                {
                    const bool has = value.IsDefined() && value.IsSequence() && value.size() == 2 && value[i].IsScalar();
                    AddNumber(column, column.name + "/" + std::to_string(i), column.label + (i == 0 ? ", first" : ", second"),
                              has ? value[i].Scalar() : "", canReset);
                }
                break;
            }
        }

        void AddPicture(const DataColumn &column, const YAML::Node &value)
        {
            if (!HasValue(value))
            {
                SettingControl file = Start(column, Kind::Text);
                file.key += std::string("/") + PictureSettings::Prefix + "picture";
                Add(file, "", false);
                return;
            }
            for (EditorSetting setting : PictureSettings::Get(ReadPicture(value)))
            {
                if (setting.control.key == std::string(PictureSettings::Prefix) + "picture")
                {
                    setting.control.hint = column.hint;
                }
                setting.control.key = column.name + "/" + setting.control.key;
                // A table can have several pictures.
                setting.control.group = column.group + (setting.control.group == "Picture" ? "" : ": " + setting.control.group);
                m_settings.push_back(setting);
            }
        }

        void AddAmounts(const DataColumn &column, const YAML::Node &value)
        {
            Names left = GetNames(m_tables.Find(column.table));
            if (value.IsDefined() && value.IsMap())
            {
                DataColumn amount = column;
                amount.min = 0.0; // Which takes it out
                amount.max = column.max.value_or(20.0);
                for (const auto &entry : value)
                {
                    const std::string name = entry.first.Scalar();
                    AddNumber(amount, column.name + "/" + name, column.label + ": " + name, entry.second.IsScalar() ? entry.second.Scalar() : "", true);
                    amount.hint.clear(); // Once is enough.
                    left.erase(std::remove(left.begin(), left.end(), name), left.end());
                }
            }
            if (!left.empty())
            {
                DataColumn more = column;
                more.hint = HasValue(value) ? "" : column.hint;
                AddNames(more, left, "", false, false, column.name + "/" + kNew, column.label + ": add");
            }
        }

        const DataTables &m_tables;
        const DataTable &m_table;
        const YAML::Node m_row; ///< Const, because looking up a field in another one adds it
        std::vector<EditorSetting> m_settings;
    };

    /// What a column holds after its control, or a part of it, was given a value
    YAML::Node MakeValue(const DataColumn &column, const YAML::Node &now, const std::string &part, const std::string &value)
    {
        switch (column.type)
        {
        case Type::Color:
            return YAML::Node(WriteColor(value));
        case Type::References:
        {
            // One name from its button, or all of them as typed
            const bool isOne = value.find(',') == std::string::npos;
            Names names = isOne && now.IsDefined() ? ReadNames(now) : Split(value);
            if (isOne && now.IsDefined())
            {
                const auto known = std::find(names.begin(), names.end(), value);
                known != names.end() ? void(names.erase(known)) : names.push_back(value);
            }
            YAML::Node list(YAML::NodeType::Sequence);
            list.SetStyle(YAML::EmitterStyle::Flow);
            for (const std::string &name : names)
            {
                list.push_back(name);
            }
            return list;
        }
        case Type::Pair:
        {
            YAML::Node pair(YAML::NodeType::Sequence);
            pair.SetStyle(YAML::EmitterStyle::Flow);
            const std::string other = std::to_string(static_cast<int>(std::max(column.min.value_or(0.0), 0.0)));
            for (size_t i = 0; i < 2; ++i)
            {
                const bool has = now.IsDefined() && now.IsSequence() && now.size() == 2 && now[i].IsScalar();
                pair.push_back(part == std::to_string(i) ? value : has ? now[i].Scalar() : other);
            }
            return pair;
        }
        case Type::Amounts:
        {
            YAML::Node amounts(YAML::NodeType::Map);
            amounts.SetStyle(YAML::EmitterStyle::Flow);
            for (const auto &entry : now)
            {
                if (now.IsMap() && entry.first.Scalar() != part)
                {
                    amounts.force_insert(entry.first, entry.second);
                }
                else if (now.IsMap() && std::strtod(value.c_str(), nullptr) > 0.0)
                {
                    amounts.force_insert(entry.first, value);
                }
            }
            if (part == kNew && !amounts[value])
            {
                amounts[value] = static_cast<int>(std::ceil(std::max(column.min.value_or(1.0), 1.0)));
            }
            return amounts;
        }
        default:
            return YAML::Node(value);
        }
    }

    YAML::Node ChangePicture(const YAML::Node &now, const std::string &key, const std::optional<std::string> &value)
    {
        YAML::Node picture = ReadPicture(now);
        if (key == std::string(PictureSettings::Prefix) + "picture")
        {
            for (const char *field : {"columns", "rows", "frame", "frames"}) // They were about the other file.
            {
                picture.remove(field);
            }
        }
        for (const auto &field : PictureSettings::Change(picture, key, value))
        {
            if (field.second.IsNull())
            {
                picture.remove(field.first.Scalar());
            }
            else
            {
                picture[field.first.Scalar()] = field.second;
            }
        }
        return WritePicture(picture);
    }
}

std::string TableEdit::ColumnOf(const std::string &key)
{
    return key.substr(0, key.find('/'));
}

std::string TableEdit::GetText(const DataColumn &column, const YAML::Node &value)
{
    if (!HasValue(value))
    {
        return "";
    }
    if (value.IsScalar())
    {
        return value.Scalar();
    }
    if (column.type == Type::Picture)
    {
        return ReadPicture(value)["picture"].as<std::string>("");
    }
    Names parts;
    for (const auto &entry : value)
    {
        if (value.IsMap())
        {
            parts.push_back((entry.second.IsScalar() ? entry.second.Scalar() + " " : "") + entry.first.Scalar());
        }
        else if (entry.IsScalar())
        {
            parts.push_back(entry.Scalar());
        }
    }
    return column.type == Type::Pair && parts.size() == 2 ? parts[0] + " x " + parts[1] : Join(parts);
}

std::vector<EditorSetting> TableEdit::GetSettings(const DataTables &tables, const DataTable &table, const std::string &row)
{
    const YAML::Node node = table.GetRow(row);
    return node.IsDefined() ? RowReader(tables, table, node).Read() : std::vector<EditorSetting>();
}

TableEdit::Change TableEdit::SetValue(const DataTables &tables, const DataTable &table, const std::string &row, const std::string &key,
                                      const std::optional<std::string> &value)
{
    if (key == DataTable::Name)
    {
        return RenameRow(tables, table, row, value.value_or(""));
    }
    Change change;
    change.row = row;
    const Draft draft(table);
    YAML::Node node = draft.GetRow(row);
    const std::string name = ColumnOf(key);
    const DataColumn *column = table.Find(name);
    if (!node.IsDefined() || !column)
    {
        change.error = "It isn't in the table any more.";
        return change;
    }
    const std::string part = key.size() > name.size() ? key.substr(name.size() + 1) : "";
    const YAML::Node now = table.GetValue(*column, node);
    if (column->type == Type::Picture && !part.empty())
    {
        node[name] = ChangePicture(now, part, value);
    }
    else if (!value && column->type == Type::Amounts)
    {
        node[name] = MakeValue(*column, now, part, "0");
    }
    else if (!value || (value->empty() && (column->optional || column->type != Type::Text)))
    {
        node.remove(name);
    }
    else
    {
        node[name] = MakeValue(*column, now, part, *value);
    }
    DropWhatDoesNotApply(draft.GetTable(), node);
    draft.Write(change);
    return change;
}

TableEdit::Change TableEdit::AddRow(const DataTable &table, const std::string &after, const std::string &like)
{
    Change change;
    change.row = FindFreeName(table, like);
    Draft draft(table);
    YAML::Node row(YAML::NodeType::Map);
    row[DataTable::Name] = change.row;
    if (const YAML::Node other = draft.GetRow(like); other.IsDefined())
    {
        for (const auto &field : other)
        {
            const DataColumn *column = table.Find(field.first.Scalar());
            if (column && !column->unique)
            {
                row[field.first.Scalar()] = YAML::Clone(field.second);
            }
        }
    }
    else
    {
        // What other columns can depend on. The rest is for the user to say, and shows as missing until then.
        for (const DataColumn &column : table.columns)
        {
            if (!column.optional && !HasValue(column.initial) && table.Applies(column, row) && (column.type == Type::Boolean || !column.options.empty()))
            {
                row[column.name] = column.type == Type::Boolean ? "false" : column.options.front().first;
            }
        }
    }
    Rows list = draft.GetList();
    const auto place = PlaceOf(list, after);
    list.insert(place == list.end() ? place : std::next(place), row);
    draft.SetList(list);
    draft.Write(change);
    return change;
}

TableEdit::Change TableEdit::RemoveRow(const DataTables &tables, const DataTable &table, const std::string &row)
{
    Change change;
    Names users;
    for (const auto &[other, user] : tables.GetUsers(table.name, row))
    {
        if (other != table.name || user != row)
        {
            users.push_back(user + " in " + other);
        }
    }
    if (!users.empty())
    {
        constexpr size_t mostNamed = 3;
        const size_t more = users.size() > mostNamed ? users.size() - mostNamed : 0;
        users.resize(users.size() - more);
        change.row = row;
        change.error = "Can't delete " + row + ": " + Join(users) + (more ? " and " + std::to_string(more) + " more" : "") +
                       (users.size() == 1 ? " uses it." : " use it.");
        return change;
    }
    Draft draft(table);
    Rows list = draft.GetList();
    const auto place = PlaceOf(list, row);
    if (place == list.end())
    {
        return change;
    }
    const auto next = list.erase(place);
    if (!list.empty())
    {
        change.row = DataTable::NameOf(next == list.end() ? list.back() : *next);
    }
    draft.SetList(list);
    draft.Write(change);
    return change;
}

TableEdit::Change TableEdit::MoveRow(const DataTable &table, const std::string &row, int by)
{
    Change change;
    change.row = row;
    Draft draft(table);
    Rows list = draft.GetList();
    const auto from = PlaceOf(list, row);
    const long to = std::distance(list.begin(), from) + by;
    if (from != list.end() && to >= 0 && to < static_cast<long>(list.size()))
    {
        Rows moved;
        moved.splice(moved.begin(), list, from);
        list.splice(std::next(list.begin(), to), moved);
        draft.SetList(list);
        draft.Write(change);
    }
    return change;
}

TableEdit::Change TableEdit::RenameRow(const DataTables &tables, const DataTable &table, const std::string &row, const std::string &name)
{
    Change change;
    change.row = row;
    if (name == row)
    {
        return change;
    }
    if (const std::string mistake = DataTables::FindNameMistake(name); !mistake.empty())
    {
        change.error = (name.empty() ? "It " : "'" + name + "' ") + mistake + ".";
        return change;
    }
    if (table.GetRow(name).IsDefined())
    {
        change.error = "There is already one named " + name + " in " + table.name + ".";
        return change;
    }
    for (const DataTable &other : tables.GetAll())
    {
        if (!other.document.IsDefined() || !other.document.IsMap())
        {
            continue; // Nothing in it can be read, let alone changed.
        }
        Draft draft(other);
        if (other.name == table.name)
        {
            draft.GetRow(row)[DataTable::Name] = name;
        }
        for (const DataColumn &column : other.columns)
        {
            if (!column.IsReference() || column.table != table.name)
            {
                continue;
            }
            if (HasValue(column.initial))
            {
                YAML::Node fields = draft.GetColumns()[column.name];
                fields["default"] = Rename(fields["default"], row, name);
            }
            for (YAML::Node user : draft.GetTable().GetRows())
            {
                if (HasValue(user[column.name]))
                {
                    user[column.name] = Rename(user[column.name], row, name);
                }
            }
        }
        draft.Write(change);
        if (!change.error.empty())
        {
            change.files.clear();
            return change;
        }
    }
    change.row = name;
    return change;
}

TableEdit::Change TableEdit::AddColumn(const DataTables &tables, const DataTable &table, const std::string &name, DataColumn::Type type,
                                       const std::string &of)
{
    Change change;
    const bool isName = !name.empty() && !std::isdigit(static_cast<unsigned char>(name[0])) &&
                        std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) || c == '_'; });
    if (!isName || name == DataTable::Name || table.Find(name))
    {
        change.error = !isName ? "A column's name has letters, numbers and _ only, and starts with a letter."
                               : "There is already a column " + name + ".";
        return change;
    }
    DataColumn column;
    column.type = type;
    Draft draft(table);
    YAML::Node fields(YAML::NodeType::Map);
    fields.SetStyle(YAML::EmitterStyle::Flow);
    fields["type"] = DataColumn::NameOf(type);
    if (type == Type::Choice)
    {
        const Names options = Split(of);
        if (options.empty())
        {
            change.error = "Write the options, with commas between them.";
            return change;
        }
        for (const std::string &option : options)
        {
            fields["options"].push_back(option);
        }
    }
    if (column.IsReference())
    {
        if (!tables.Find(of))
        {
            change.error = "Pick the table that it refers to.";
            return change;
        }
        fields["table"] = of;
    }
    // The rows that are there don't have it yet.
    fields["optional"] = true;
    draft.GetColumns()[name] = fields;
    draft.Write(change);
    return change;
}

std::string TableEdit::StartTable()
{
    return "columns:\n  label: text\n\nrows:\n  - name: first\n    label: First\n";
}
