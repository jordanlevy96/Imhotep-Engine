/** @file LightSettings.cpp Turns a scene's environment block into the editor's controls, and back. */
#include "editor/LightSettings.h"

#include "systems/SceneEnvironment.h"
#include "systems/SkySun.h"

#include <cstdio>
#include <cstdlib>

namespace
{
    constexpr const char *AROUND = "sun.around";
    constexpr const char *HEIGHT = "sun.height";
    constexpr const char *FOLLOW = "sun.followSky";

    SettingControl Control(const char *group, const char *key, const char *label, const char *hint)
    {
        SettingControl control;
        control.group = group;
        control.key = key;
        control.label = label;
        control.hint = hint;
        return control;
    }

    SettingControl Slider(const char *group, const char *key, const char *label, double min, double max, int digits,
                          const char *hint)
    {
        SettingControl control = Control(group, key, label, hint);
        control.kind = SettingControl::Kind::Slider;
        control.min = min;
        control.max = max;
        control.digits = digits;
        return control;
    }

    std::string ToText(float value)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.6g", value);
        return text;
    }

    /// Whether the scene gives this field of its environment, by path.
    bool IsAuthored(const YAML::Node &scene, const std::string &path)
    {
        YAML::Node node = scene["environment"];
        for (size_t start = 0; start < path.size();)
        {
            if (!node || !node.IsMap())
            {
                return false;
            }
            const size_t end = std::min(path.find('.', start), path.size());
            node.reset(node[path.substr(start, end - start)]);
            start = end + 1;
        }
        return node && !node.IsNull();
    }
}

std::vector<EditorSetting> LightSettings::Get(const YAML::Node &scene, bool skyHasSun)
{
    const SceneEnvironment light = SceneEnvironment::FromScene(scene);
    const SunAngles angles = SunAngles::FromLight(light.sunDirection);
    std::vector<EditorSetting> settings;
    const auto add = [&](const SettingControl &control, const std::string &value)
    {
        const bool angle = control.key == AROUND || control.key == HEIGHT;
        settings.push_back(EditorSetting::Of(control, value, IsAuthored(scene, angle ? "sun.direction" : control.key)));
    };
    const auto addColor = [&](SettingControl control, const glm::vec3 &color)
    {
        control.kind = SettingControl::Kind::Slider;
        const std::string key = control.key;
        for (int i = 0; i < 3; ++i)
        {
            control.channel = std::string(1, "rgb"[i]);
            control.key = key + "." + control.channel;
            add(control, ToText(color[i]));
        }
    };

    SettingControl from = Control("Sun", FOLLOW, "Light comes from",
                                  skyHasSun ? "The sun in the sky: move it, and light and shadows move too."
                                  : light.sunFollowsSky ? "Nothing in this scene draws a sun, so its own direction counts."
                                                        : "The second needs a sky with a sun, such as SkyBackground.lua.");
    from.kind = SettingControl::Kind::Choice;
    from.options = {{"false", "Its own direction"}, {"true", "The sun in the sky"}};
    add(from, light.sunFollowsSky ? "true" : "false");
    if (light.sunFollowsSky && skyHasSun)
    {
        add(Slider("Sun", "sun.raise", "Above the sky's sun", -30, 90, 1,
                   "Degrees. Lifts the light, not the sun you see. A low sun lights little but edges."),
            ToText(light.sunRaise));
    }
    else
    {
        add(Slider("Sun", HEIGHT, "Height", -90, 90, 0, "Low makes long shadows, 90 is overhead."),
            ToText(angles.height));
        add(Slider("Sun", AROUND, "Around", -180, 180, 0,
                   "0 is behind the scene, 90 right, -90 left, 180 behind you."),
            ToText(angles.around));
    }
    add(Slider("Sun", "sun.intensity", "Strength", 0, 5, 2, "0 is no sun."), ToText(light.sunIntensity));
    add(Slider("Sun", "sun.shadows", "Shadows", 0, 1, 2, "How dark they are. 0 is none."),
        ToText(light.sunShadows));
    addColor(Control("Sun", "sun.color", "Color", ""), light.sunColor);
    addColor(Control("Surroundings", "ambient.sky", "From above",
                     "Light on sides that face up, also in shadow. Darker makes shadows stand out."),
             light.ambientSky);
    addColor(Control("Surroundings", "ambient.ground", "From below", "Light on sides that face down."),
             light.ambientGround);
    add(Slider("Surroundings", "exposure", "Brightness", 0, 3, 2, "Of all lit objects."),
        ToText(light.exposure));
    return settings;
}

std::map<std::string, std::optional<std::string>> LightSettings::Change(const YAML::Node &scene, const std::string &key,
                                                                       const std::optional<std::string> &value)
{
    if (key != AROUND && key != HEIGHT)
    {
        // Off is what a scene without the field has.
        return {{key, key == FOLLOW && value == "false" ? std::nullopt : value}};
    }
    if (!value)
    {
        return {{"sun.direction", std::nullopt}};
    }
    SunAngles angles = SunAngles::FromLight(SceneEnvironment::FromScene(scene).sunDirection);
    (key == AROUND ? angles.around : angles.height) = std::strtof(value->c_str(), nullptr);
    const glm::vec3 direction = angles.ToLight();
    return {{"sun.direction.x", ToText(direction.x)},
            {"sun.direction.y", ToText(direction.y)},
            {"sun.direction.z", ToText(direction.z)}};
}
