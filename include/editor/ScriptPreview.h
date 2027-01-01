/** @file ScriptPreview.h The settings a scene's Lua scripts offer the editor, and what those scripts show in the scene view. */
#pragma once

#include "Camera.h"
#include "controllers/Registry.h"
#include "editor/SettingControl.h"

#include <sol/sol.hpp>
#include <yaml-cpp/yaml.h>

#include <map>
#include <string>
#include <vector>

/**
 * Loads the scene's Lua scripts for the editor, without the game around them.
 *
 * A script's file runs on its own, with only Lua's basic functions in reach, to read its `controls`. A file that needs
 * more than that has no settings here. `editorPreview` in the script then says what the editor may show:
 *
 * - `true` calls its ready(). For scripts whose ready() only tells a renderer what to draw, such as the sky and the ground.
 * - A function is called instead of ready(), and may create objects, as the script does in the game.
 *
 * Both get the engine's functions and the scene's modules, and run again after each change to the script's settings.
 * The objects belong to the preview: they are in the scene view, not in the scene, so nothing can save them.
 */
class ScriptPreview
{
public:
    using Setting = EditorSetting;

    /// What a preview finds around it.
    struct Surroundings
    {
        std::map<std::string, EntityID> objects; ///< The scene's objects in the scene view, by name
        glm::vec3 camera = glm::vec3(0.0f);      ///< Where the scene is seen from
    };

    /// Loads what changed since the last call and shows it.
    void Show(const YAML::Node &scene, const ResourceFolders &resources, const Surroundings &surroundings);

    /// Forgets every script, so the next Show() reads all files again, and takes away what they showed.
    void Clear();

    /// The settings of an object's script, empty when it offers none.
    std::vector<Setting> GetSettings(const std::string &object) const;

    /// What an object's script offers, without values. Empty when it offers nothing.
    std::vector<SettingControl> GetControls(const std::string &object) const;

    /// Why an object's preview failed, or empty.
    std::string GetError(const std::string &object) const;

    /// The object's script shows itself in the scene view, with things it created or by telling a renderer what to draw.
    bool IsShown(const std::string &object) const;

    /// What an object's script created in the scene view.
    std::vector<EntityID> GetCreated(const std::string &object) const;

    /// The object whose script created this entity, or empty.
    std::string GetOwner(EntityID entity) const;

private:
    struct Script
    {
        std::string source; ///< The component and all else that the preview depends on, to see changes
        sol::environment environment;
        sol::table table;
        std::vector<SettingControl> controls;
        bool preview = false;
        std::vector<EntityID> created;
        std::string error;
    };

    static Script Load(const std::string &object, const YAML::Node &component, const ResourceFolders &resources);
    /// Loads the scene's `scripts` for one preview, connected as in the game, and lets it see them as SceneModules.
    void AddModules(Script &script, const YAML::Node &scene, const ResourceFolders &resources);
    void Run(const std::string &object, Script &script, const YAML::Node &scene, const ResourceFolders &resources,
             const Surroundings &surroundings);
    static void DestroyCreated(Script &script);
    static void HideBackgrounds();

    std::map<std::string, Script> m_scripts; ///< By object name
    Camera m_camera{1.0f, 1.0f};             ///< The game's camera, for previews. A script may move it.
};
