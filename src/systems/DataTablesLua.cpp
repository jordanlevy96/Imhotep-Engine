/** @file DataTablesLua.cpp Turns data tables into Lua values. */
#include "systems/DataTablesLua.h"

#include <cmath>
#include <utility>

namespace
{
    using Type = DataColumn::Type;

    sol::object ToNumber(sol::state_view lua, const YAML::Node &value)
    {
        double number = 0.0;
        if (!value.IsScalar() || !YAML::convert<double>::decode(value, number) || !std::isfinite(number))
        {
            return sol::make_object(lua, sol::lua_nil);
        }
        // 3 and not 3.0, also as text.
        return number == std::floor(number) && std::abs(number) < 1e15 ? sol::make_object(lua, static_cast<lua_Integer>(number))
                                                                      : sol::make_object(lua, number);
    }

    sol::object ToBoolean(sol::state_view lua, const YAML::Node &value)
    {
        bool flag = false;
        return value.IsScalar() && YAML::convert<bool>::decode(value, flag) ? sol::make_object(lua, flag) : sol::make_object(lua, sol::lua_nil);
    }

    std::string TextOf(const YAML::Node &value) { return value.IsScalar() ? value.Scalar() : std::string(); }

    /// As RegisterSprite takes it
    sol::object ToPicture(sol::state_view lua, const YAML::Node &value)
    {
        sol::table picture = lua.create_table();
        if (!value.IsMap())
        {
            picture["picture"] = TextOf(value);
            return picture;
        }
        for (const auto &field : value)
        {
            const std::string name = TextOf(field.first);
            if (name == "picture" || name == "facing")
            {
                picture[name] = TextOf(field.second);
            }
            else
            {
                const sol::object number = ToNumber(lua, field.second);
                picture[name] = number.get_type() == sol::type::number ? number : ToBoolean(lua, field.second);
            }
        }
        return picture;
    }

    sol::object ToLua(sol::state_view lua, const DataColumn &column, const YAML::Node &value)
    {
        sol::table list = lua.create_table();
        switch (column.type)
        {
        case Type::Text:
        case Type::Choice:
        case Type::Color:
        case Type::Reference:
            return sol::make_object(lua, TextOf(value));
        case Type::Number:
            return ToNumber(lua, value);
        case Type::Boolean:
            return ToBoolean(lua, value);
        case Type::Picture:
            return ToPicture(lua, value);
        case Type::References:
            for (size_t i = 0; value.IsSequence() && i < value.size(); ++i)
            {
                list.add(TextOf(value[i]));
            }
            return list;
        case Type::Amounts:
            for (const auto &entry : value)
            {
                if (value.IsMap())
                {
                    list[TextOf(entry.first)] = ToNumber(lua, entry.second);
                }
            }
            return list;
        case Type::Pair:
            for (size_t i = 0; value.IsSequence() && i < value.size(); ++i)
            {
                list.add(ToNumber(lua, value[i]));
            }
            return list;
        }
        return sol::make_object(lua, sol::lua_nil);
    }

    sol::table ToLua(sol::state_view lua, const DataTable &table)
    {
        sol::table rows = lua.create_table();
        for (const YAML::Node &row : table.GetRows())
        {
            sol::table fields = lua.create_table();
            const std::string name = DataTable::NameOf(row);
            fields[DataTable::Name] = name;
            for (const DataColumn &column : table.columns)
            {
                if (const YAML::Node value = table.GetValue(column, row); value.IsDefined())
                {
                    fields[column.name] = ToLua(lua, column, value);
                }
            }
            rows.add(fields);
            rows[name] = fields;
        }
        return rows;
    }
}

void SetDataTables(sol::state_view lua, const DataTables &tables)
{
    sol::table all = lua.create_table();
    std::string names;
    for (const DataTable &table : tables.GetAll())
    {
        all[table.name] = ToLua(lua, table);
        names += (names.empty() ? "" : ", ") + table.name;
    }
    sol::table api = lua.create_table();
    api["Get"] = [all, names](const std::string &name) -> sol::object
    {
        const sol::object table = all[name];
        if (table.get_type() != sol::type::table)
        {
            throw sol::error("DataTables.Get: there is no table '" + name + "'" + (names.empty() ? ". The game has none" : ". There is " + names));
        }
        return table;
    };
    // What a script needs to tint something in the scene with a color from a table.
    api["Rgb"] = [](const std::string &text) -> std::tuple<float, float, float, float>
    {
        const auto color = DataTables::ReadColor(text);
        if (!color)
        {
            throw sol::error("DataTables.Rgb: '" + text + "' is no color such as \"#33aa55\"");
        }
        return {color->r, color->g, color->b, color->a};
    };
    lua["DataTables"] = api;
}
