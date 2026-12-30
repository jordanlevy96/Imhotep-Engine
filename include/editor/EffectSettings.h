/** @file EffectSettings.h The screen effects there are, and what the editor can set on them. */
#pragma once

#include "editor/SettingControl.h"
#include "systems/SceneEffect.h"
#include "util/ShaderSettings.h"

#include <map>
#include <string>
#include <vector>

/** Reads shaders' settings (ShaderSetting) as the same controls that Lua scripts list. Files are read once, until Clear(). */
class EffectSettings
{
public:
    /// Names of the files in shaders/effects, sorted.
    static std::vector<std::string> ListEffects(const ResourceFolders &resources);

    /// What its shader file says on the first line, after "// Name: ".
    static std::string Describe(const ResourceFolders &resources, const std::string &name);

    /// An effect's settings with the values it has in the scene. Empty when its file has none or can't be read.
    std::vector<EditorSetting> Get(const SceneEffect &effect, const ResourceFolders &resources);

    /// What is wrong with an effect, short of compiling it, or empty.
    std::string GetError(const SceneEffect &effect, const ResourceFolders &resources);

    void Clear() { m_files.clear(); }

private:
    struct File
    {
        std::vector<SettingControl> controls;
        std::map<std::string, float> start; ///< The shader's own values, by key
        std::string error;                  ///< About the braces, which only the editor reads
    };

    const File &Read(const std::string &name, const ResourceFolders &resources);

    std::map<std::string, File> m_files; ///< By effect name
};
