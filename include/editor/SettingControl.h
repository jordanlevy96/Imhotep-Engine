/** @file SettingControl.h Sliders, colors, choices and texts that scripts and shaders offer the editor. */
#pragma once

#include "util/ResourceFolders.h"

#include <sol/sol.hpp>

#include <optional>
#include <string>
#include <utility>
#include <vector>

/** One setting of a Lua script or a shader, as the editor offers it. docs/architecture/API_CONTRACTS.md has the format. */
struct SettingControl
{
    enum class Kind
    {
        Slider, ///< A number between min and max
        Choice, ///< One of options
        Color,  ///< As CSS writes it (ColorText), with a picker
        Text    ///< Typed
    };

    Kind kind = Kind::Text;
    std::string key; ///< Field of the script or uniform of the shader, and its name in the scene file
    std::string label;
    std::string hint;
    std::string group;
    double min = 0.0;
    double max = 1.0;
    int digits = 2;
    std::string channel;                                      ///< "r", "g" or "b" for a slider that is part of a color
    std::vector<std::pair<std::string, std::string>> options; ///< Value and label
    bool several = false;                                     ///< A choice of any number of them. The value lists them with commas.
    std::string files; ///< Text that must be comma-separated files in the resources, as in "models/*.obj"

    /// Every line of a table's `controls` list; a color counts as three. Lines without a key or label are left out.
    static std::vector<SettingControl> ReadList(const sol::table &owner);

    /// A slider's value with the cursor this far across it (0 left, 1 right; clamped).
    std::string At(double across) const;
    /// How far across a slider a value is, from 0 to 1.
    double Across(double value) const;
    /// A slider's value with its digits.
    std::string Format(double value) const;
    /// The scene's text for what someone typed, or empty with an error. A number may lie past the slider's ends.
    std::optional<std::string> FromTyping(const std::string &typed, const ResourceFolders &resources,
                                          std::string &error) const;

    /// A Lua number, boolean or string as scene files write it.
    static std::string TextOf(const sol::object &value);
};

/** A setting with the value it has now. */
struct EditorSetting
{
    SettingControl control;
    std::string value;     ///< What the script or shader uses now
    double across = 0.0;   ///< Sliders: how far across the value is
    bool authored = false; ///< The scene sets it

    /// For a slider, finds the value's place, and writes it with the slider's digits.
    static EditorSetting Of(const SettingControl &control, const std::string &value, bool authored);
};
