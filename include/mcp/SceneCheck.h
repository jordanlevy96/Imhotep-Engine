/** @file SceneCheck.h Find everything wrong with a saved scene and its Lua files without running them. */
#pragma once

#include "editor/SceneDocument.h"

#include <string>
#include <vector>

/**
 * @brief Check one saved scene
 *
 * Covers YAML and scene structure, component types and fields, the files they name, light references,
 * and the syntax of every Lua file the scene loads. Module contracts, shader compilation and runtime
 * errors need a play run (imhotep --play).
 *
 * @param resourceRoot The project's res/ directory
 * @param scenePath Scene file relative to resourceRoot
 * @return Every problem found; empty if the scene is fine
 */
std::vector<SceneProblem> CheckScene(const std::string &resourceRoot, const std::string &scenePath);
