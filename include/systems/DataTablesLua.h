/** @file DataTablesLua.h A game's data tables for its scripts: the Lua table DataTables. */
#pragma once

#include "systems/DataTables.h"

#include <sol/sol.hpp>

/**
 * @brief Gives scripts these tables, in place of those they had
 *
 * `DataTables.Get("machines")` is the list of its rows, each also under its name. docs/architecture/DATA_TABLES.md says how
 * each type of column arrives. Tables with mistakes come as far as they can be read, for the editor's previews; a game
 * doesn't start with any.
 */
void SetDataTables(sol::state_view lua, const DataTables &tables);
