/**
 * @file GridRoute.h
 * @brief Finding a way over a grid, around its machines, and walking it
 */

#pragma once

#include "gridsim/GridWalker.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace imhotep::gridsim
{
    /**
     * @brief The tiles to walk over, each next to the one before. The last one is where it leads.
     *
     * The first is the one it starts from, because a walker that stands at its edge could bump into something
     * beside it on the way to the second.
     */
    struct GridRoute
    {
        std::vector<TilePos> tiles;
        std::size_t next = 0; ///< The tile that the walker is on its way to

        bool IsDone() const { return next >= tiles.size(); }

        /// What is left of it as a short text, for a save: the next tile, then a digit for each step after it.
        std::string Pack() const;
        static std::optional<GridRoute> Unpack(const std::string& text);
    };

    enum class WalkState : std::uint8_t
    {
        Walking,
        There,
        Blocked ///< Something was built in its way: find a new route
    };

    /**
     * @brief One step along a route, from the middle of one tile to the middle of the next
     * @param distance In units, TileUnits to a tile
     */
    WalkState Follow(GridWalker& walker, const GridSim& sim, GridRoute& route, int distance);

    /**
     * @brief Finds the shortest way for a walker that is at most a tile wide
     *
     * It goes around machines and over belts, and diagonally only where both tiles beside the step are free. The same
     * grid and start always give the same route. It keeps its memory from one search to the next, so make one for a
     * grid and use it for everyone who walks there.
     */
    class RouteFinder
    {
    public:
        static constexpr int DefaultLimit = 20000;

        /// @param limit A search gives up after so many tiles. Without a way there it would look at all it can reach.
        explicit RouteFinder(const GridSim& sim, int limit = DefaultLimit);

        /// To this tile.
        std::optional<GridRoute> Onto(const GridSim& sim, TilePos from, TilePos to);

        /// To the nearest tile that shares an edge with these tiles, such as those of a machine.
        std::optional<GridRoute> Beside(const GridSim& sim, TilePos from, TilePos at, TilePos size);

        /// To the nearest chest or maker that offers an item. @p found becomes that piece.
        std::optional<GridRoute> BesideItem(const GridSim& sim, TilePos from, ItemID item, PieceID& found);

    private:
        struct Mark
        {
            std::uint32_t search = 0; ///< Which search wrote this. Any other number: not seen yet.
            std::uint32_t cost = 0;
            std::uint8_t step = 0; ///< The way it was come to
            bool isDone = false;
        };
        struct Open
        {
            std::uint32_t total = 0; ///< Cost until here and the least that can be left
            std::uint32_t order = 0; ///< Equal ones in the order they were found, so that the result never varies
            TilePos at;
        };

        template <typename IsGoal, typename Estimate>
        std::optional<GridRoute> Search(const GridSim& sim, TilePos from, IsGoal isGoal, Estimate estimate);

        TileLayer<Mark> m_marks;
        std::vector<Open> m_open;
        std::uint32_t m_search = 0;
        int m_limit;
    };
} // namespace imhotep::gridsim
