/**
 * @file Config.h
 * @brief Application configuration structure
 */

#pragma once

#include "util/ResourceFolders.h"

#include <string>

/**
 * @brief Application configuration loaded from YAML
 *
 * Shared configuration structure used by both Game and Editor applications.
 * Populated by ConfigLoader::LoadConfig() from settings.yaml files.
 */
struct Config
{
    float WindowWidth = 800;              ///< Initial window width (default: 800)
    float WindowHeight = 600;             ///< Initial window height (default: 600)
    int AntiAliasing = 4;                 ///< Samples per pixel for smooth edges: 0 (off), 2, 4 or 8
    int ShadowMapSize = 2048;             ///< Width and height of the sun's shadow map in pixels, 0 for no shadows
    float targetFPS = 60;                 ///< Target frames per second (default: 60)
    std::string ResourcePath = "../res/"; ///< The engine's own resources, with a / at the end
    std::string GamePath = "";            ///< The game's own folder, or empty when the game is in ResourcePath
    std::string LogPath = "../logs/";     ///< Base path for logs
    std::string AppName = "Imhotep";      ///< Application name (default: "Imhotep")
    std::string ScenePath = "";           ///< Optional scene file to load (a name in GetResources())
    std::string HTMLPath = "";            ///< Optional HTML template file to load (a name in GetResources())
    std::string CSSPath = "";             ///< Optional CSS file to load (a name in GetResources())
    std::string LuaStatePath = "";        ///< Optional Lua state file to load (a name in GetResources())
    std::string TablesPath = "tables";    ///< Folder of the game's data tables (a name in GetResources()). It may be missing
    std::string TemplateName = "game";    ///< Optional name of template to register with ReactiveUI
    bool Fullscreen = false;              ///< Start in fullscreen mode
    bool Debug = false;                   ///< Enable debug mode

    // Python configuration (for bundled distribution)
    std::string PythonHome = "";          ///< Python home directory (empty = auto-detect)
    std::string PythonPath = "";          ///< Additional Python module paths
    bool BundledPython = false;           ///< True if using bundled Python runtime

    /// Where to look up what scenes, scripts and this config name. The engine's own files come from ResourcePath.
    ResourceFolders GetResources() const { return {GamePath, ResourcePath}; }
};
