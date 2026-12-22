/**
 * @file StressScene.h
 * @brief Procedural scene with thousands of entities for measuring ECS systems
 *
 * Builds entities straight into the Registry (no YAML, no GL resources), so it runs
 * headless. The mix exercises each CPU system the game loop runs:
 * - HierarchySystem: every entity, grouped as one root plus N children
 * - TweenSystem: a share of entities with an always-active scale tween
 * - ScriptSystem: a share of entities with a Lua object whose process() moves it
 */

#pragma once

#include "controllers/Registry.h"

#include <cstdint>
#include <sol/sol.hpp>

namespace imhotep::perf
{
    /**
     * @brief What the stress scene contains
     */
    struct StressSceneConfig
    {
        size_t entities = 5000;       ///< Total entities to create
        int scriptedPercent = 20;     ///< Share of entities with a Lua script (0-100)
        int tweenedPercent = 50;      ///< Share of entities with an active tween (0-100)
        size_t childrenPerRoot = 4;   ///< Children under each root (0 = all roots)
        uint32_t seed = 1;            ///< Seed for positions and component choice
        float tweenSeconds = 3600.0f; ///< Tween length; long so tweens stay active during a run
    };

    /**
     * @brief What BuildStressScene created
     */
    struct StressSceneStats
    {
        size_t entities = 0;  ///< Entities created
        size_t roots = 0;     ///< Entities with no parent
        size_t children = 0;  ///< Entities parented to a root
        size_t scripted = 0;  ///< Entities with a ScriptComponent
        size_t tweened = 0;   ///< Entities with a Tween
    };

    /**
     * @brief Bind the Lua helpers the stress script needs and load its class
     * @param lua Lua state that will own the stress script objects
     * @param registry Registry the script moves entities in
     * @return false if the embedded script failed to load
     */
    bool PrepareStressLua(sol::state &lua, Registry &registry);

    /**
     * @brief Create the stress scene's entities and components
     * @param registry Registry to populate (existing entities are left alone)
     * @param lua Lua state prepared with PrepareStressLua()
     * @param config Scene shape
     * @return Counts of what was created
     */
    StressSceneStats BuildStressScene(Registry &registry, sol::state &lua, const StressSceneConfig &config);
}
