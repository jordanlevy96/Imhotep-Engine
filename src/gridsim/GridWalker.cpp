/** @file GridWalker.cpp Walking over a grid. */
#include "gridsim/GridWalker.h"

#include <algorithm>

namespace imhotep::gridsim
{
    namespace
    {
        /// Tile of a place in units, also for places west and north of the grid.
        int TileOf(int place)
        {
            return place >= 0 ? place / TileUnits : -((-place + TileUnits - 1) / TileUnits);
        }

        /**
         * How far a square can go along one axis. `front` is its edge on that side, `from` and `to` its
         * edges across. Looks at each tile the front edge comes into, one after the other.
         */
        template <typename Blocked>
        int FreeWay(int front, int move, int from, int to, Blocked blocked)
        {
            const int way = move > 0 ? 1 : -1;
            // The edge belongs to the last tile the square covers, so it is on the inner side of it.
            const int inside = move > 0 ? front - 1 : front;
            for (int tile = TileOf(inside) + way; way * tile <= way * TileOf(inside + move); tile += way)
            {
                for (int across = TileOf(from); across <= TileOf(to - 1); ++across)
                {
                    if (blocked(tile, across))
                    {
                        const int wall = move > 0 ? tile * TileUnits : (tile + 1) * TileUnits;
                        return wall - front;
                    }
                }
            }
            return move;
        }
    } // namespace

    bool GridWalker::Move(const GridSim &sim, int moveX, int moveY)
    {
        const int half = size / 2;
        int movedX = 0;
        int movedY = 0;
        if (moveX != 0)
        {
            movedX = FreeWay(x + (moveX > 0 ? half : -half), moveX, y - half, y + half,
                             [&sim](int tile, int across) { return sim.IsInTheWay({tile, across}); });
            x += movedX;
        }
        if (moveY != 0)
        {
            movedY = FreeWay(y + (moveY > 0 ? half : -half), moveY, x - half, x + half,
                             [&sim](int tile, int across) { return sim.IsInTheWay({across, tile}); });
            y += movedY;
        }
        return movedX != 0 || movedY != 0;
    }

    bool GridWalker::IsOn(TilePos at, TilePos tiles) const
    {
        const int half = size / 2;
        return x + half > at.x * TileUnits && x - half < (at.x + tiles.x) * TileUnits && y + half > at.y * TileUnits &&
               y - half < (at.y + tiles.y) * TileUnits;
    }

    bool GridWalker::Reaches(TilePos at, TilePos tiles, int reach) const
    {
        const auto apart = [](int place, int from, int count)
        {
            const int start = from * TileUnits;
            const int end = (from + count) * TileUnits;
            return static_cast<std::int64_t>(std::max({start - place, place - end, 0}));
        };
        const std::int64_t acrossX = apart(x, at.x, tiles.x);
        const std::int64_t acrossY = apart(y, at.y, tiles.y);
        return acrossX * acrossX + acrossY * acrossY <= static_cast<std::int64_t>(reach) * reach;
    }

    TilePos GridWalker::Tile() const
    {
        return {TileOf(x), TileOf(y)};
    }
} // namespace imhotep::gridsim
