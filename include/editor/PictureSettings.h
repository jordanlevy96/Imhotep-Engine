/** @file PictureSettings.h An object's picture, as sliders and buttons in the editor. */
#pragma once

#include "editor/SettingControl.h"
#include "util/ResourceFolders.h"

#include <yaml-cpp/yaml.h>

#include <optional>
#include <string>
#include <vector>

/**
 * What an object's Sprite component says, as the same controls that scripts, the light and effects have.
 *
 * Keys start with Prefix, to tell them from the settings of a script on the same object.
 */
namespace PictureSettings
{
    constexpr const char *Prefix = "picture/";

    /// The component's settings, or none if it can't be read
    std::vector<EditorSetting> Get(const YAML::Node &component);

    /// Whether a key is one of these
    bool IsKey(const std::string &key);

    /**
     * @brief What to write for a new value: fields of the component. A null one takes the field out, for its default.
     *
     * Cutting the file into fewer frames also changes which frames play, if some of them are gone.
     */
    YAML::Node Change(const YAML::Node &component, const std::string &key, const std::optional<std::string> &value);

    /// Every picture in the resource folders, as scene files name it, each once and in order of name
    std::vector<std::string> ListFiles(const ResourceFolders &resources);
}
