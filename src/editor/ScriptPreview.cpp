/** @file ScriptPreview.cpp Reads scripts' settings and shows sky and ground in the editor. */
#include "editor/ScriptPreview.h"

#include "controllers/ScriptManager.h"
#include "editor/SceneDocument.h"
#include "systems/ScriptFields.h"
#include "systems/SkyBackgroundRenderer.h"
#include "systems/TiledBackgroundRenderer.h"
#include "util/Logger.h"
#include "util/Shader.h"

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

    std::string ToText(const sol::object &value)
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
}

std::vector<ScriptControl> ScriptControl::ReadList(const sol::table &script)
{
    std::vector<ScriptControl> controls;
    const sol::object list = script["controls"];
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
        ScriptControl control;
        control.key = line.get_or<std::string>("key", "");
        control.label = line.get_or<std::string>("label", control.key);
        control.hint = line.get_or<std::string>("hint", "");
        control.group = line.get_or<std::string>("group", "Settings");
        control.files = line.get_or<std::string>("files", "");
        if (control.key.empty() || !ScriptFields::IsScriptField(control.key))
        {
            LOG_WARNING("[ScriptPreview] Line {} of a controls list needs a key", i);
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
                    const std::string value = ToText(choice.as<sol::table>()["value"]);
                    control.options.emplace_back(value, choice.as<sol::table>().get_or<std::string>("label", value));
                }
                else
                {
                    control.options.emplace_back(ToText(choice), ToText(choice));
                }
            }
        }
        else if (line.get_or("color", false))
        {
            control.kind = Kind::Slider;
            for (const char *channel : {"r", "g", "b"})
            {
                ScriptControl part = control;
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

std::string ScriptControl::Format(double value) const
{
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f", digits, value);
    // -0.00 would read as a mistake.
    return std::strtod(text, nullptr) == 0.0 && text[0] == '-' ? text + 1 : text;
}

std::string ScriptControl::At(double across) const
{
    return Format(min + std::clamp(across, 0.0, 1.0) * (max - min));
}

double ScriptControl::Across(double value) const
{
    return std::clamp((value - min) / (max - min), 0.0, 1.0);
}

std::optional<std::string> ScriptControl::FromTyping(const std::string &typed, const std::string &resourceRoot,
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
        if (!SceneDocument::IsResourceFile(resourceRoot + "/" + folder, name, extension))
        {
            error = name.empty() ? label + " has an empty name in its list."
                                 : "There is no " + extension + " file named '" + name + "' in " + folder + "/.";
            return std::nullopt;
        }
        list += (list.empty() ? "" : ",") + std::filesystem::path(name).lexically_normal().generic_string();
    }
    return list;
}

ScriptPreview::Script ScriptPreview::Load(const std::string &object, const YAML::Node &component,
                                          const std::string &resourceRoot)
{
    Script script;
    script.component = YAML::Dump(component);

    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    script.environment = sol::environment(lua, sol::create);
    for (const char *name : {"assert", "error", "getmetatable", "ipairs", "math", "next", "pairs", "pcall", "rawget",
                             "rawset", "select", "setmetatable", "string", "table", "tonumber", "tostring", "type"})
    {
        script.environment[name] = lua[name];
    }
    const std::string path = resourceRoot + "/" + component["script"].as<std::string>("");
    const auto result = lua.safe_script_file(path, script.environment, sol::script_pass_on_error);
    if (!result.valid())
    {
        const sol::error error = result;
        const std::string reason = error.what();
        LOG_INFO("[ScriptPreview] {} does not load without its game, so it has no settings here: {}", object,
                 reason.substr(0, reason.find('\n')));
        return script;
    }
    const sol::object table = script.environment[object];
    if (table.get_type() != sol::type::table)
    {
        return script;
    }
    script.table = table.as<sol::table>();
    script.controls = ScriptControl::ReadList(script.table);
    script.preview = script.table.get_or("editorPreview", false);
    ScriptFields::Apply(script.table, component);
    if (script.preview)
    {
        // From here on the script sees the engine's functions. What it defines still stays in its own environment.
        sol::table meta = lua.create_table();
        meta["__index"] = lua.globals();
        script.environment[sol::metatable_key] = meta;
    }
    return script;
}

void ScriptPreview::Run(const std::string &object, Script &script)
{
    script.error.clear();
    const sol::object ready = script.table["ready"];
    if (ready.get_type() != sol::type::function)
    {
        return;
    }
    const auto result = ready.as<sol::protected_function>()(script.table);
    if (!result.valid())
    {
        const sol::error error = result;
        script.error = error.what();
        LOG_WARNING("[ScriptPreview] {}: {}", object, script.error);
    }
}

void ScriptPreview::HideAll()
{
    SkyBackgroundRenderer::GetInstance().SetEnabled(false);
    TiledBackgroundRenderer::GetInstance().SetEnabled(false);
}

void ScriptPreview::Clear()
{
    m_scripts.clear();
    HideAll();
}

void ScriptPreview::Show(const YAML::Node &scene, const std::string &resourceRoot)
{
    std::map<std::string, Script> scripts;
    std::vector<std::string> changed;
    for (const auto &object : scene["scene"]["objects"])
    {
        const auto name = object["name"].as<std::string>();
        for (const auto &component : object["components"])
        {
            if (component["type"].as<std::string>("") != "LuaScript" || scripts.count(name) > 0)
            {
                continue;
            }
            const auto known = m_scripts.find(name);
            if (known != m_scripts.end() && known->second.component == YAML::Dump(component))
            {
                scripts.emplace(name, std::move(known->second));
                m_scripts.erase(known);
            }
            else
            {
                scripts.emplace(name, Load(name, component, resourceRoot));
                changed.push_back(name);
            }
        }
    }

    // What is left in m_scripts was replaced or removed. A removed one still draws, so start over without it.
    const bool removed = std::any_of(m_scripts.begin(), m_scripts.end(), [&](const auto &old)
    {
        const auto now = scripts.find(old.first);
        return old.second.preview && (now == scripts.end() || !now->second.preview);
    });
    m_scripts = std::move(scripts);
    if (removed)
    {
        HideAll();
    }
    for (auto &[name, script] : m_scripts)
    {
        if (script.preview && (removed || std::find(changed.begin(), changed.end(), name) != changed.end()))
        {
            Run(name, script);
        }
    }
}

std::vector<ScriptPreview::Setting> ScriptPreview::GetSettings(const std::string &object) const
{
    std::vector<Setting> settings;
    const auto found = m_scripts.find(object);
    if (found == m_scripts.end() || found->second.controls.empty())
    {
        return settings;
    }
    const sol::table &script = found->second.table;

    // A script whose values depend on more than its fields says what it uses with settings().
    sol::table values = script;
    const sol::object method = script["settings"];
    if (method.get_type() == sol::type::function)
    {
        const auto result = method.as<sol::protected_function>()(script);
        if (result.valid() && result.get_type() == sol::type::table)
        {
            values = result.get<sol::table>();
        }
    }
    const sol::table authored = script["__sceneFields"];
    for (const auto &control : found->second.controls)
    {
        Setting setting;
        setting.control = control;
        setting.authored = authored.get_or(control.key, false);
        const sol::object value = ScriptFields::Get(values, control.key);
        setting.value = ToText(value.valid() ? value : ScriptFields::Get(script, control.key));
        if (control.kind == ScriptControl::Kind::Slider)
        {
            if (const auto number = ToNumber(setting.value))
            {
                setting.across = control.Across(*number);
                setting.value = control.Format(*number);
            }
        }
        settings.push_back(std::move(setting));
    }
    return settings;
}

std::string ScriptPreview::GetError(const std::string &object) const
{
    const auto found = m_scripts.find(object);
    return found == m_scripts.end() ? "" : found->second.error;
}
