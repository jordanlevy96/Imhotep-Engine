/** @file ScriptFields.cpp Hands a LuaScript component's scene fields to its script. */
#include "systems/ScriptFields.h"

#include <cstdio>
#include <utility>

namespace
{
    /// The table that holds the field, and the field's name in it.
    std::pair<sol::table, std::string> Locate(const sol::table &script, const std::string &key)
    {
        const size_t dot = key.find('.');
        if (dot != std::string::npos)
        {
            const sol::object owner = script[key.substr(0, dot)];
            if (owner.get_type() == sol::type::table)
            {
                return {owner.as<sol::table>(), key.substr(dot + 1)};
            }
        }
        return {script, key};
    }
}

sol::object ScriptFields::Get(const sol::table &script, const std::string &key)
{
    const auto [owner, name] = Locate(script, key);
    return owner[name];
}

void ScriptFields::Set(sol::table script, const std::string &key, const std::string &text)
{
    auto [owner, name] = Locate(script, key);
    const sol::type type = owner[name].get_type();
    if (type == sol::type::number)
    {
        // Lua's own reading of the text, so 24 stays an integer and 0.5 a float.
        lua_State *lua = script.lua_state();
        if (lua_stringtonumber(lua, text.c_str()) != 0)
        {
            owner[name] = sol::stack::pop<sol::object>(lua);
            return;
        }
    }
    else if (type == sol::type::boolean && (text == "true" || text == "false"))
    {
        owner[name] = text == "true";
        return;
    }
    owner[name] = text;
}

void ScriptFields::SetAuthored(sol::table script, const std::string &key, const std::string &text)
{
    Set(script, key, text);
    if (script["__sceneFields"].get_type() != sol::type::table)
    {
        script["__sceneFields"] = sol::state_view(script.lua_state()).create_table();
    }
    script["__sceneFields"][key] = true;
}

sol::table ScriptFields::GetUsed(const sol::table &script)
{
    const sol::object method = script["settings"];
    if (method.get_type() == sol::type::function)
    {
        const auto result = method.as<sol::protected_function>()(script);
        if (result.valid() && result.get_type() == sol::type::table)
        {
            return result.get<sol::table>();
        }
    }
    return script;
}

std::string ScriptFields::TextOf(const sol::object &value)
{
    switch (value.get_type())
    {
    case sol::type::string:
        return value.as<std::string>();
    case sol::type::boolean:
        return value.as<bool>() ? "true" : "false";
    case sol::type::number:
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.10g", value.as<double>());
        return text;
    }
    default:
        return "";
    }
}

void ScriptFields::Apply(sol::table script, const YAML::Node &component)
{
    sol::table authored = sol::state_view(script.lua_state()).create_table();
    for (const auto &field : component)
    {
        const auto key = field.first.as<std::string>();
        if (IsScriptField(key))
        {
            Set(script, key, field.second.as<std::string>());
            authored[key] = true;
        }
    }
    script["__sceneFields"] = authored;
}
