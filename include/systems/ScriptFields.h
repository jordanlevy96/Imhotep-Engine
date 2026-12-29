/** @file ScriptFields.h Hands a LuaScript component's scene fields to its script. Shared by the game and the editor. */
#pragma once

#include <sol/sol.hpp>
#include <yaml-cpp/yaml.h>
#include <string>

namespace ScriptFields
{
    /// Every field but these two goes to the script.
    inline bool IsScriptField(const std::string &key) { return key != "type" && key != "script"; }

    /// A field of the script, or nil. "sunPos.y" is field y of the table sunPos.
    sol::object Get(const sol::table &script, const std::string &key);

    /// Sets a field from scene text. A field that is already a number or a boolean in the script stays one;
    /// anything else becomes a string. "sunPos.y" sets field y of sunPos when the script has that table.
    void Set(sol::table script, const std::string &key, const std::string &text);

    /// Sets every script field of the component, and lists them in the script's __sceneFields (name to true),
    /// so a script can tell what the scene asked for from its own defaults.
    void Apply(sol::table script, const YAML::Node &component);
}
