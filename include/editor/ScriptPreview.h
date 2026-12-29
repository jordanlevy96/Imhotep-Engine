/** @file ScriptPreview.h The settings a scene's Lua scripts offer the editor, and what those scripts draw behind the scene. */
#pragma once

#include "editor/SettingControl.h"

#include <sol/sol.hpp>
#include <yaml-cpp/yaml.h>

#include <map>
#include <string>
#include <vector>

/**
 * Loads the scene's Lua scripts for the editor, without the game around them.
 *
 * A script's file runs on its own, with only Lua's basic functions in reach, to read its `controls`. A file that needs
 * more than that has no settings here. A script with `editorPreview = true` then also gets its ready() called with the
 * engine's functions, and again after each change to its settings. That is meant for scripts whose ready() only
 * tells a renderer what to draw, such as the sky and the ground.
 */
class ScriptPreview
{
public:
    using Setting = EditorSetting;

    /// Loads what changed since the last call and shows it.
    void Show(const YAML::Node &scene, const std::string &resourceRoot);

    /// Forgets every script, so the next Show() reads all files again, and turns off what they drew.
    void Clear();

    /// The settings of an object's script, empty when it offers none.
    std::vector<Setting> GetSettings(const std::string &object) const;

    /// Why an object's preview failed, or empty.
    std::string GetError(const std::string &object) const;

private:
    struct Script
    {
        std::string component; ///< The component as in the scene, to see changes
        sol::environment environment;
        sol::table table;
        std::vector<SettingControl> controls;
        bool preview = false;
        std::string error;
    };

    static Script Load(const std::string &object, const YAML::Node &component, const std::string &resourceRoot);
    static void Run(const std::string &object, Script &script);
    static void HideAll();

    std::map<std::string, Script> m_scripts; ///< By object name
};
