/**
 * @file Config.h
 * @brief Application configuration structure
 */

#pragma once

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
    std::string ResourcePath = "../res/"; ///< Base path for resources
    std::string LogPath = "../logs/";     ///< Base path for logs
    std::string AppName = "Imhotep";      ///< Application name (default: "Imhotep")
    std::string ScenePath = "";           ///< Optional scene file to load (relative to res/)
    std::string HTMLPath = "";            ///< Optional HTML template file to load (relative to res/)
    std::string CSSPath = "";             ///< Optional CSS file to load (relative to res/)
    std::string LuaStatePath = "";        ///< Optional Lua state file to load (relative to res/)
    std::string TemplateName = "game";    ///< Optional name of template to register with ReactiveUI
    bool Fullscreen = false;              ///< Start in fullscreen mode
    bool Debug = false;                   ///< Enable debug mode

    // Python configuration (for bundled distribution)
    std::string PythonHome = "";          ///< Python home directory (empty = auto-detect)
    std::string PythonPath = "";          ///< Additional Python module paths
    bool BundledPython = false;           ///< True if using bundled Python runtime

    // Audio configuration
    float MasterVolume = 1.0f;            ///< Master audio volume (0.0-1.0)
    float MusicVolume = 0.7f;             ///< Music volume multiplier (0.0-1.0)
    float SFXVolume = 1.0f;              ///< SFX volume multiplier (0.0-1.0)
    bool AudioMuted = false;              ///< Start with audio muted
};
