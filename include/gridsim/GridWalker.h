/**
 * @file GridWalker.h
 * @brief A figure that walks over a grid and bumps into its machines
 */

#pragma once

#include "gridsim/GridSim.h"

namespace imhotep::gridsim
{
    /**
     * @brief A square figure at a free place on a grid, not tied to the tiles
     *
     * Places are in belt units, TileUnits to a tile, counted from the grid's north-west corner. They are
     * whole numbers like everything in GridSim, so a run with the same walks repeats exactly. A walker
     * isn't part of a grid: any number can walk on one, and a game saves where they are.
     *
     * Machines and the edge of the grid are in its way. Belts aren't: it walks over them.
     */
    struct GridWalker
    {
        int x = 0; ///< Its middle
        int y = 0;
        int size = TileUnits / 2; ///< From side to side

        /**
         * @brief Moves it, as far as nothing is in the way
         *
         * First along x, then along y, so that it slides along a wall it walks into at an angle.
         * When it stands inside something, such as a machine placed on it, it can walk out.
         *
         * @return true if it moved
         */
        bool Move(const GridSim &sim, int moveX, int moveY);

        /// True if some of it is on these tiles. A machine placed there would be on top of it.
        bool IsOn(TilePos at, TilePos tiles = {1, 1}) const;

        /// True if the nearest point of these tiles is at most @p reach units from its middle.
        bool Reaches(TilePos at, TilePos tiles, int reach) const;

        /// The tile its middle is on.
        TilePos Tile() const;
    };
} // namespace imhotep::gridsim
