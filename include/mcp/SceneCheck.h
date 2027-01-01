/** @file SceneCheck.h Find everything wrong with a saved scene and its Lua files without running them. */
#pragma once

#include "editor/SceneDocument.h"

#include <string>
#include <vector>

/**
 * @brief Check one saved scene
 *
 * Covers YAML and scene structure, component types and fields, the files they name, light references,
 * the syntax of every Lua file the scene loads, and the data tables of a game that has its own folder. Module contracts, shader compilation and runtime
 * errors need a play run (imhotep --play).
 *
 * @param resources The game's folder, if it has its own, and the engine's res/
 * @param scenePath Scene file, a name in resources
 * @return Every problem found; empty if the scene is fine
 */
std::vector<SceneProblem> CheckScene(const ResourceFolders &resources, const std::string &scenePath);
