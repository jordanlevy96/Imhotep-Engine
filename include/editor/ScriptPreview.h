/** @file ScriptPreview.h The settings a scene's Lua scripts offer the editor, and what those scripts draw behind the scene. */
#pragma once

#include <sol/sol.hpp>
#include <yaml-cpp/yaml.h>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/** One line of a script's `controls` list. docs/architecture/API_CONTRACTS.md has the format. */
struct ScriptControl
{
    enum class Kind
    {
        Slider, ///< A number between min and max
        Choice, ///< One of options
        Text    ///< Typed
    };

    Kind kind = Kind::Text;
    std::string key; ///< Field of the script, and of its component in the scene file
    std::string label;
    std::string hint;
    std::string group;
    double min = 0.0;
    double max = 1.0;
    int digits = 2;
    std::string channel;                                      ///< "r", "g" or "b" for a slider that is part of a color
    std::vector<std::pair<std::string, std::string>> options; ///< Value and label
    std::string files; ///< Text that must be comma-separated files in the resources, as in "models/*.obj"

    /// Every control the script table lists; a color counts as three. Lines without a key or label are left out.
    static std::vector<ScriptControl> ReadList(const sol::table &script);

    /// A slider's value with the cursor this far across it (0 left, 1 right; clamped).
    std::string At(double across) const;
    /// How far across a slider a value is, from 0 to 1.
    double Across(double value) const;
    /// A slider's value with its digits.
    std::string Format(double value) const;
    /// The scene's text for what someone typed, or empty with an error. A number may lie past the slider's ends.
    std::optional<std::string> FromTyping(const std::string &typed, const std::string &resourceRoot,
                                          std::string &error) const;
};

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
    struct Setting
    {
        ScriptControl control;
        std::string value;    ///< What the script uses now
        double across = 0.0;  ///< Sliders: how far across the value is
        bool authored = false; ///< The scene sets it
    };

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
        std::vector<ScriptControl> controls;
        bool preview = false;
        std::string error;
    };

    static Script Load(const std::string &object, const YAML::Node &component, const std::string &resourceRoot);
    static void Run(const std::string &object, Script &script);
    static void HideAll();

    std::map<std::string, Script> m_scripts; ///< By object name
};
