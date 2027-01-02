/** @file GridRoute.cpp Finding a way over a grid, and walking it. */
#include "gridsim/GridRoute.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>

namespace imhotep::gridsim
{
    namespace
    {
        /// Straight steps first. A diagonal one is 1.4 times as long.
        constexpr TilePos Steps[] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
        constexpr int StepCount = 8;
        constexpr std::uint32_t StraightCost = 10;
        constexpr std::uint32_t DiagonalCost = 14;

        constexpr int Middle(int tile)
        {
            return tile * TileUnits + TileUnits / 2;
        }

        /// The least that the way to these tiles can cost.
        std::uint32_t LeastCost(TilePos from, TilePos at, TilePos size)
        {
            const int x = std::max({at.x - from.x, from.x - (at.x + size.x - 1), 0});
            const int y = std::max({at.y - from.y, from.y - (at.y + size.y - 1), 0});
            const auto diagonal = static_cast<std::uint32_t>(std::min(x, y));
            return diagonal * DiagonalCost + (static_cast<std::uint32_t>(std::max(x, y)) - diagonal) * StraightCost;
        }
    } // namespace

    // ------------------------------------------------------------------------
    // Routes
    // ------------------------------------------------------------------------

    std::string GridRoute::Pack() const
    {
        if (IsDone())
        {
            return {};
        }
        std::string text = std::to_string(tiles[next].x) + "," + std::to_string(tiles[next].y) + ",";
        for (std::size_t i = next + 1; i < tiles.size(); ++i)
        {
            const TilePos step{tiles[i].x - tiles[i - 1].x, tiles[i].y - tiles[i - 1].y};
            text += static_cast<char>('0' + (std::find(std::begin(Steps), std::end(Steps), step) - std::begin(Steps)));
        }
        return text;
    }

    std::optional<GridRoute> GridRoute::Unpack(const std::string& text)
    {
        GridRoute route;
        if (text.empty())
        {
            return route;
        }
        TilePos at;
        const char *place = text.data();
        const char *const end = place + text.size();
        for (int *number : {&at.x, &at.y})
        {
            const auto [after, problem] = std::from_chars(place, end, *number);
            if (problem != std::errc{} || after == end || *after != ',' || *number < 0 || *number >= GridSim::MaxSide)
            {
                return std::nullopt;
            }
            place = after + 1;
        }
        route.tiles.push_back(at);
        for (; place != end; ++place)
        {
            if (*place < '0' || *place >= '0' + StepCount)
            {
                return std::nullopt;
            }
            at = at + Steps[*place - '0'];
            route.tiles.push_back(at);
        }
        return route;
    }

    WalkState Follow(GridWalker& walker, const GridSim& sim, GridRoute& route, int distance)
    {
        while (!route.IsDone())
        {
            const TilePos to = route.tiles[route.next];
            const int x = Middle(to.x) - walker.x;
            const int y = Middle(to.y) - walker.y;
            const double length = std::hypot(x, y);
            if (length > 0.0 && distance <= 0)
            {
                return WalkState::Walking;
            }
            const bool arrives = length <= distance;
            const double share = arrives ? 1.0 : distance / length;
            const int moveX = static_cast<int>(std::lround(x * share));
            const int moveY = static_cast<int>(std::lround(y * share));
            const GridWalker before = walker;
            walker.Move(sim, moveX, moveY);
            if (walker.x != before.x + moveX || walker.y != before.y + moveY)
            {
                return WalkState::Blocked;
            }
            if (!arrives)
            {
                return WalkState::Walking;
            }
            distance -= static_cast<int>(std::lround(length));
            ++route.next;
        }
        return WalkState::There;
    }

    // ------------------------------------------------------------------------
    // Finding them
    // ------------------------------------------------------------------------

    RouteFinder::RouteFinder(const GridSim& sim, int limit) : m_marks(sim.Width(), sim.Height()), m_limit(limit) {}

    std::optional<GridRoute> RouteFinder::Onto(const GridSim& sim, TilePos from, TilePos to)
    {
        if (sim.IsInTheWay(to) && !(from == to))
        {
            return std::nullopt;
        }
        return Search(
            sim, from, [to](TilePos at) { return at == to; }, [to](TilePos at) { return LeastCost(at, to, {1, 1}); });
    }

    std::optional<GridRoute> RouteFinder::Beside(const GridSim& sim, TilePos from, TilePos at, TilePos size)
    {
        return Search(
            sim, from,
            [at, size](TilePos tile)
            {
                const bool inColumns = tile.x >= at.x && tile.x < at.x + size.x;
                const bool inRows = tile.y >= at.y && tile.y < at.y + size.y;
                return (inColumns && (tile.y == at.y - 1 || tile.y == at.y + size.y)) ||
                       (inRows && (tile.x == at.x - 1 || tile.x == at.x + size.x));
            },
            [at, size](TilePos tile) { return LeastCost(tile, at + TilePos{-1, -1}, size + TilePos{2, 2}); });
    }

    std::optional<GridRoute> RouteFinder::BesideItem(const GridSim& sim, TilePos from, ItemID item, PieceID& found)
    {
        return Search(
            sim, from,
            [&sim, item, &found](TilePos tile)
            {
                for (int i = 0; i < 4; ++i)
                {
                    const TilePos beside = tile + Steps[i];
                    if (sim.Offers(beside, item) != 0)
                    {
                        found = sim.At(beside);
                        return true;
                    }
                }
                return false;
            },
            [](TilePos) { return 0u; });
    }

    template <typename IsGoal, typename Estimate>
    std::optional<GridRoute> RouteFinder::Search(const GridSim& sim, TilePos from, IsGoal isGoal, Estimate estimate)
    {
        if (!m_marks.Contains(from))
        {
            return std::nullopt;
        }
        if (++m_search == 0) // All numbers were used once, so old marks could look new.
        {
            m_marks = TileLayer<Mark>(m_marks.Width(), m_marks.Height());
            m_search = 1;
        }
        const auto isLater = [](const Open& a, const Open& b)
        {
            return a.total != b.total ? a.total > b.total : a.order > b.order;
        };
        m_open.clear();
        m_open.push_back({estimate(from), 0, from});
        m_marks.Set(from, {m_search, 0, StepCount, false});

        std::uint32_t order = 0;
        for (int looked = 0; !m_open.empty() && looked < m_limit;)
        {
            std::pop_heap(m_open.begin(), m_open.end(), isLater);
            const TilePos at = m_open.back().at;
            m_open.pop_back();
            Mark mark = m_marks.Get(at);
            if (mark.isDone)
            {
                continue;
            }
            mark.isDone = true;
            m_marks.Set(at, mark);
            ++looked;

            // Someone can stand in a machine that was just built on them. They walk out, but don't stay there.
            if (!sim.IsInTheWay(at) && isGoal(at))
            {
                GridRoute route;
                for (TilePos tile = at;;)
                {
                    route.tiles.push_back(tile);
                    const std::uint8_t step = m_marks.Get(tile).step;
                    if (step == StepCount)
                    {
                        break;
                    }
                    tile = {tile.x - Steps[step].x, tile.y - Steps[step].y};
                }
                std::reverse(route.tiles.begin(), route.tiles.end());
                return route;
            }

            bool isFree[4];
            for (int i = 0; i < 4; ++i)
            {
                isFree[i] = !sim.IsInTheWay(at + Steps[i]);
            }
            for (int i = 0; i < StepCount; ++i)
            {
                const TilePos to = at + Steps[i];
                // Steps 4 to 7 go between two straight ones: north and east, east and south, and so on.
                const bool canGo = i < 4 ? isFree[i] : isFree[i - 4] && isFree[(i - 3) % 4] && !sim.IsInTheWay(to);
                if (!canGo)
                {
                    continue;
                }
                const std::uint32_t cost = mark.cost + (i < 4 ? StraightCost : DiagonalCost);
                const Mark seen = m_marks.Get(to);
                if (seen.search == m_search && (seen.isDone || seen.cost <= cost))
                {
                    continue;
                }
                m_marks.Set(to, {m_search, cost, static_cast<std::uint8_t>(i), false});
                m_open.push_back({cost + estimate(to), ++order, to});
                std::push_heap(m_open.begin(), m_open.end(), isLater);
            }
        }
        return std::nullopt;
    }
} // namespace imhotep::gridsim
