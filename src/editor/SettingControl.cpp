/** @file SettingControl.cpp Reads lists of settings from Lua tables, and converts slider places and typed text. */
#include "editor/SettingControl.h"

#include "editor/ColorText.h"
#include "editor/SceneDocument.h"
#include "systems/ScriptFields.h"
#include "util/Logger.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>

namespace
{
    std::string Trim(const std::string &text)
    {
        const auto first = text.find_first_not_of(" \t\r\n");
        return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    }

    /// The whole text as a finite number, or empty.
    std::optional<double> ToNumber(const std::string &text)
    {
        const std::string trimmed = Trim(text);
        char *end = nullptr;
        const double number = std::strtod(trimmed.c_str(), &end);
        if (trimmed.empty() || *end != '\0' || !std::isfinite(number) || std::abs(number) > 1e9)
        {
            return std::nullopt;
        }
        return number;
    }
}

std::string SettingControl::TextOf(const sol::object &value)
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

std::vector<SettingControl> SettingControl::ReadList(const sol::table &owner)
{
    std::vector<SettingControl> controls;
    const sol::object list = owner["controls"];
    if (list.get_type() != sol::type::table)
    {
        return controls;
    }
    const sol::table lines = list.as<sol::table>();
    for (size_t i = 1; i <= lines.size(); ++i)
    {
        const sol::object entry = lines[i];
        if (entry.get_type() != sol::type::table)
        {
            continue;
        }
        const sol::table line = entry.as<sol::table>();
        SettingControl control;
        control.key = line.get_or<std::string>("key", "");
        control.label = line.get_or<std::string>("label", control.key);
        control.hint = line.get_or<std::string>("hint", "");
        control.group = line.get_or<std::string>("group", "Settings");
        control.files = line.get_or<std::string>("files", "");
        if (control.key.empty() || !ScriptFields::IsScriptField(control.key))
        {
            LOG_WARNING("[SettingControl] Line {} of a controls list needs a key", i);
            continue;
        }

        const sol::object options = line["options"];
        const sol::optional<double> min = line["min"];
        const sol::optional<double> max = line["max"];
        if (options.get_type() == sol::type::table)
        {
            control.kind = Kind::Choice;
            const sol::table choices = options.as<sol::table>();
            for (size_t option = 1; option <= choices.size(); ++option)
            {
                const sol::object choice = choices[option];
                if (choice.get_type() == sol::type::table)
                {
                    const std::string value = TextOf(choice.as<sol::table>()["value"]);
                    control.options.emplace_back(value, choice.as<sol::table>().get_or<std::string>("label", value));
                }
                else
                {
                    control.options.emplace_back(TextOf(choice), TextOf(choice));
                }
            }
        }
        else if (line.get_or("color", false))
        {
            control.kind = Kind::Slider;
            for (const char *channel : {"r", "g", "b"})
            {
                SettingControl part = control;
                part.channel = channel;
                part.key += std::string(".") + channel;
                controls.push_back(part);
            }
            continue;
        }
        else if (min && max && *min < *max)
        {
            control.kind = Kind::Slider;
            control.min = *min;
            control.max = *max;
            control.digits = std::clamp(line.get_or("digits", 2), 0, 6);
        }
        controls.push_back(control);
    }
    return controls;
}

std::string SettingControl::Format(double value) const
{
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f", digits, value);
    // -0.00 would read as a mistake.
    return std::strtod(text, nullptr) == 0.0 && text[0] == '-' ? text + 1 : text;
}

std::string SettingControl::At(double across) const
{
    return Format(min + std::clamp(across, 0.0, 1.0) * (max - min));
}

double SettingControl::Across(double value) const
{
    return std::clamp((value - min) / (max - min), 0.0, 1.0);
}

std::optional<std::string> SettingControl::FromTyping(const std::string &typed, const ResourceFolders &resources,
                                                     std::string &error) const
{
    if (kind == Kind::Slider)
    {
        const auto number = ToNumber(typed);
        if (!number)
        {
            error = label + " needs a number.";
            return std::nullopt;
        }
        return Format(*number);
    }
    if (kind == Kind::Color)
    {
        const std::string text = Trim(typed);
        if (!ColorText::Read(text))
        {
            error = "Write a color as #00ff00 or as rgba(0, 255, 0, 0.5).";
            return std::nullopt;
        }
        return text;
    }
    const auto star = files.find("/*");
    if (star == std::string::npos)
    {
        return Trim(typed);
    }

    const std::string folder = files.substr(0, star);
    const std::string extension = files.substr(star + 2);
    std::istringstream names(typed + ","); // Also finds an empty name after a last comma.
    std::string name;
    std::string list;
    while (std::getline(names, name, ','))
    {
        name = Trim(name);
        if (!resources.Has(folder, name, extension))
        {
            error = name.empty() ? label + " has an empty name in its list."
                                 : "There is no " + extension + " file named '" + name + "' in " + folder + "/.";
            return std::nullopt;
        }
        list += (list.empty() ? "" : ",") + std::filesystem::path(name).lexically_normal().generic_string();
    }
    return list;
}

EditorSetting EditorSetting::Of(const SettingControl &control, const std::string &value, bool authored)
{
    EditorSetting setting{control, value, 0.0, authored};
    if (control.kind == SettingControl::Kind::Slider)
    {
        if (const auto number = ToNumber(value))
        {
            setting.across = control.Across(*number);
            setting.value = control.Format(*number);
        }
    }
    return setting;
}
