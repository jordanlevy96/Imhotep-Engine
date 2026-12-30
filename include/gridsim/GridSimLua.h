/**
 * @file GridSimLua.h
 * @brief Lua side of the grid simulation: machine files, and the GridSim type for scripts
 *
 * Library imhotep_gridsim_lua. The simulation itself (GridSim.h) doesn't need Lua.
 */

#pragma once

#include "gridsim/GridSim.h"

#include <memory>
#include <sol/sol.hpp>
#include <string>

namespace imhotep::gridsim
{
    /**
     * @brief Adds the items and pieces that a machine file describes
     *
     * @param file What the file returned: `items`, a list of names, and `pieces`, a list of tables
     *             (docs/architecture/GRID_SIMULATION.md has the fields)
     * @param catalog Gets the types, in the order of the file. Half filled when this fails.
     * @param error Says which piece and which field is wrong
     * @return false if the file has a mistake; one that isn't a known field counts too
     */
    bool ReadMachines(const sol::table &file, Catalog &catalog, std::string &error);

    /**
     * @brief Makes the globals `GridSim` and `GridWalker` in a Lua state
     *
     * Scripts create a grid with `GridSim.new(machines, width, height)` and call Step() on every tick.
     */
    void RegisterGridSim(sol::state_view lua);
} // namespace imhotep::gridsim
