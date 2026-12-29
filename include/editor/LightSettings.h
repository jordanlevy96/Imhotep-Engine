/** @file LightSettings.h The scene's light, as sliders in the editor. */
#pragma once

#include "editor/SettingControl.h"

#include <yaml-cpp/yaml.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

/**
 * What a scene's `environment` says about light, as the same controls that scripts and effects have.
 *
 * Most keys are the field's path in `environment`, such as "sun.color.r". "sun.around" and "sun.height" are angles that
 * stand for `sun.direction`, because its x, y and z can't be set one at a time without turning the light in odd ways.
 */
namespace LightSettings
{
    /**
     * The settings with the values the scene's light has.
     * @param skyHasSun Whether a script says where the sky's sun is. Without one, a light that should follow it shines
     *                  in its own direction, and the settings show that one.
     */
    std::vector<EditorSetting> Get(const YAML::Node &scene, bool skyHasSun);

    /// What to write for a new value: fields of `environment` by path. No value takes a field out, for its default.
    std::map<std::string, std::optional<std::string>> Change(const YAML::Node &scene, const std::string &key,
                                                             const std::optional<std::string> &value);
}
