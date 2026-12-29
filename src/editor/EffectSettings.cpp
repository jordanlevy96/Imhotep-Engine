/** @file EffectSettings.cpp Turns the settings of effect shaders into the editor's controls. */
#include "editor/EffectSettings.h"

#include "controllers/ScriptManager.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>

namespace
{
    /// The braces behind a uniform as a line of a controls list. Throws if they are not a Lua table.
    sol::table ReadControl(const ShaderSetting &setting)
    {
        sol::state &lua = ScriptManager::GetInstance().GetLuaState();
        const sol::environment nothing(lua, sol::create);
        const auto result = lua.safe_script("return " + setting.control, nothing, sol::script_pass_on_error);
        if (!result.valid() || result.get_type() != sol::type::table)
        {
            throw std::runtime_error("the braces behind '" + setting.name + "' are not a Lua table");
        }
        sol::table control = result.get<sol::table>();
        control["key"] = setting.name;
        switch (setting.type)
        {
        case ShaderSetting::Type::Whole:
            control["digits"] = 0;
            break;
        case ShaderSetting::Type::Switch:
            control["options"] = lua.create_table_with(1, lua.create_table_with("value", 0, "label", "Off"),
                                                       2, lua.create_table_with("value", 1, "label", "On"));
            break;
        case ShaderSetting::Type::Color:
            control["color"] = true;
            break;
        case ShaderSetting::Type::Number:
            break;
        }
        return control;
    }

    std::string ToText(float value)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.6g", value);
        return text;
    }
}

std::vector<std::string> EffectSettings::ListEffects(const std::string &resourceRoot)
{
    std::vector<std::string> names;
    std::error_code error;
    const auto folder = std::filesystem::path(SceneEffect::FileFor(resourceRoot, "")).parent_path();
    for (const auto &file : std::filesystem::directory_iterator(folder, error))
    {
        if (file.path().extension() == ".shader")
        {
            names.push_back(file.path().stem().string());
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string EffectSettings::Describe(const std::string &resourceRoot, const std::string &name)
{
    std::ifstream file(SceneEffect::FileFor(resourceRoot, name));
    std::string line;
    std::getline(file, line);
    const std::string start = "// " + name + ": ";
    if (line.compare(0, start.size(), start) != 0 || line.size() == start.size())
    {
        return "";
    }
    line = line.substr(start.size(), line.find_last_not_of("\r. ") + 1 - start.size());
    line[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(line[0])));
    return line;
}

const EffectSettings::File &EffectSettings::Read(const std::string &name, const std::string &resourceRoot)
{
    const auto known = m_files.find(name);
    if (known != m_files.end())
    {
        return known->second;
    }
    File &file = m_files[name];
    std::vector<ShaderSetting> settings;
    try
    {
        settings = ShaderSetting::ReadFile(SceneEffect::FileFor(resourceRoot, name));
    }
    catch (const std::exception &)
    {
        return file; // SceneEffect::FindProblems() says why.
    }
    sol::table lines = ScriptManager::GetInstance().GetLuaState().create_table();
    for (const ShaderSetting &setting : settings)
    {
        file.start.insert(setting.start.begin(), setting.start.end());
        try
        {
            lines.add(ReadControl(setting));
        }
        catch (const std::exception &problem)
        {
            file.error = name + ".shader line " + std::to_string(setting.line) + ": " + problem.what();
        }
    }
    file.controls = SettingControl::ReadList(
        ScriptManager::GetInstance().GetLuaState().create_table_with("controls", lines));
    return file;
}

std::vector<EditorSetting> EffectSettings::Get(const SceneEffect &effect, const std::string &resourceRoot)
{
    std::vector<EditorSetting> settings;
    const File &file = Read(effect.name, resourceRoot);
    for (const SettingControl &control : file.controls)
    {
        const auto given = effect.settings.find(control.key);
        const bool authored = given != effect.settings.end();
        settings.push_back(EditorSetting::Of(control, ToText(authored ? given->second : file.start.at(control.key)), authored));
    }
    return settings;
}

std::string EffectSettings::GetError(const SceneEffect &effect, const std::string &resourceRoot)
{
    std::string text;
    for (const auto &problem : effect.FindProblems(resourceRoot))
    {
        text += (text.empty() ? "" : " ") + problem.message + ".";
    }
    return text.empty() ? Read(effect.name, resourceRoot).error : text;
}
