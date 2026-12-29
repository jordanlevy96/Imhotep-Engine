/** @file SceneEffect.cpp Reads the effects list of a scene file, and the presets. No OpenGL, so tools can use it too. */

#include "systems/SceneEffect.h"
#include "util/ShaderSettings.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <set>

namespace
{
    float ReadNumber(const YAML::Node &node, const std::string &name)
    {
        bool on = false;
        const float number = node.IsScalar() ? node.as<float>(NAN) : NAN;
        if (std::isfinite(number))
        {
            return number;
        }
        if (node.IsScalar() && YAML::convert<bool>::decode(node, on))
        {
            return on ? 1.0f : 0.0f;
        }
        throw YAML::Exception(node.Mark(), "'" + name + "' must be a number");
    }

    SceneEffect ReadEffect(const YAML::Node &node)
    {
        if (!node.IsMap() || !node["effect"] || !node["effect"].IsScalar())
        {
            throw YAML::Exception(node.Mark(), "every entry of 'effects' needs an 'effect' with the name of its shader");
        }
        SceneEffect effect;
        effect.name = node["effect"].as<std::string>();
        for (const auto &field : node)
        {
            const auto key = field.first.as<std::string>();
            if (key == "enabled")
            {
                if (!field.second.IsScalar() || !YAML::convert<bool>::decode(field.second, effect.enabled))
                {
                    throw YAML::Exception(field.second.Mark(), "'enabled' must be true or false");
                }
            }
            else if (key != "effect")
            {
                effect.settings[key] = ReadNumber(field.second, effect.name + "." + key);
            }
        }
        return effect;
    }
}

std::string SceneEffect::FileFor(const std::string &resourceRoot, const std::string &name)
{
    return (std::filesystem::path(resourceRoot) / "shaders" / "effects" / (name + ".shader")).generic_string();
}

std::vector<SceneEffect> SceneEffect::ListFromScene(const YAML::Node &scene)
{
    std::vector<SceneEffect> effects;
    const YAML::Node environment = scene["environment"];
    if (environment && environment.IsMap() && environment["glow"])
    {
        SceneEffect bloom;
        bloom.name = Bloom;
        for (const auto &field : environment["glow"])
        {
            const auto key = field.first.as<std::string>();
            bloom.settings[key] = ReadNumber(field.second, "glow." + key);
        }
        effects.push_back(std::move(bloom));
    }
    const YAML::Node list = scene["effects"];
    if (!list || list.IsNull())
    {
        return effects;
    }
    if (!list.IsSequence())
    {
        throw YAML::Exception(list.Mark(), "'effects' must be a list");
    }
    for (const auto &entry : list)
    {
        effects.push_back(ReadEffect(entry));
    }
    return effects;
}

std::vector<SceneEffect::Problem> SceneEffect::FindProblems(const std::string &resourceRoot) const
{
    std::error_code error;
    const std::string file = FileFor(resourceRoot, name);
    if (name.empty() || name.find_first_of("/\\") != std::string::npos || !std::filesystem::is_regular_file(file, error))
    {
        return {{"", "There is no effect '" + name + "': shaders/effects/" + name + ".shader is missing"}};
    }
    std::set<std::string> known;
    std::string list;
    try
    {
        for (const ShaderSetting &setting : ShaderSetting::ReadFile(file))
        {
            for (const auto &[key, value] : setting.start)
            {
                known.insert(key);
                list += (list.empty() ? "" : ", ") + key;
            }
        }
    }
    catch (const std::exception &problem)
    {
        return {{"", problem.what()}};
    }
    std::vector<Problem> problems;
    for (const auto &[key, value] : settings)
    {
        if (known.count(key) == 0)
        {
            problems.push_back({key, "'" + name + "' has no setting '" + key + (list.empty() ? "'" : "', only " + list)});
        }
    }
    return problems;
}

std::string EffectPreset::FileFor(const std::string &resourceRoot, const std::string &id)
{
    return (std::filesystem::path(resourceRoot) / "shaders" / "effects" / "presets" / (id + ".yaml")).generic_string();
}

std::vector<EffectPreset> EffectPreset::List(const std::string &resourceRoot)
{
    std::vector<EffectPreset> presets;
    std::error_code error;
    const auto folder = std::filesystem::path(FileFor(resourceRoot, "")).parent_path();
    for (const auto &file : std::filesystem::directory_iterator(folder, error))
    {
        if (file.path().extension() != ".yaml")
        {
            continue;
        }
        EffectPreset preset;
        preset.id = preset.label = file.path().stem().string();
        try
        {
            const YAML::Node content = YAML::LoadFile(file.path().string());
            preset.label = content["name"].as<std::string>(preset.id);
            preset.hint = content["hint"].as<std::string>("");
        }
        catch (const YAML::Exception &problem)
        {
            preset.hint = problem.what();
        }
        presets.push_back(std::move(preset));
    }
    std::sort(presets.begin(), presets.end(), [](const auto &a, const auto &b) { return a.id < b.id; });
    return presets;
}
