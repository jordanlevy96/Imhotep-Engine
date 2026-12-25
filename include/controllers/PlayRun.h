/** @file PlayRun.h Play a scene for a fixed number of ticks with no visible window and report what happened. */
#pragma once

#include <cstdint>
#include <ostream>
#include <string>

class Game;

struct PlayRunOptions
{
    std::string configPath;
    std::string scenePath;      ///< Relative to res/; empty plays the config's own scene
    int ticks = 600;            ///< Fixed simulation ticks, at the config's targetFPS
    std::uint32_t seed = 1;     ///< Seeds Lua's math.random
};

/**
 * @brief Initialize the game, run its simulation as fast as it goes, and shut it down
 *
 * The window stays hidden and nothing is drawn, but loading still uses OpenGL, so shader and mesh
 * errors show up (and headless Linux needs xvfb-run). Physical input is ignored. The report on @p out
 * is a header, a PlayLog, the named objects that moved, and a result line; the same game, ticks and
 * seed give the same report.
 *
 * @return true if every tick ran, or the game closed itself, with no error logged
 */
bool RunPlay(Game &game, const PlayRunOptions &options, std::ostream &out);
