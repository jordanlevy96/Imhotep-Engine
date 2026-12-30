/**
 * @file Grid.h
 * @brief Tiles, directions and per-tile storage for the grid simulation
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace imhotep::gridsim
{
    /// Which way a piece faces. Each value is a quarter turn clockwise from the one before.
    enum class Direction : std::uint8_t
    {
        North, ///< Towards smaller y
        East,  ///< Towards larger x
        South, ///< Towards larger y
        West   ///< Towards smaller x
    };

    constexpr Direction Turned(Direction direction, int quarterTurns = 1)
    {
        return static_cast<Direction>((static_cast<int>(direction) + quarterTurns) & 3);
    }

    constexpr Direction Opposite(Direction direction)
    {
        return Turned(direction, 2);
    }

    /// A tile's place on the grid: x grows to the east, y to the south.
    struct TilePos
    {
        int x = 0;
        int y = 0;

        friend constexpr bool operator==(TilePos a, TilePos b) { return a.x == b.x && a.y == b.y; }
        friend constexpr bool operator!=(TilePos a, TilePos b) { return !(a == b); }
        friend constexpr TilePos operator+(TilePos a, TilePos b) { return {a.x + b.x, a.y + b.y}; }
    };

    /// One tile's step in a direction.
    constexpr TilePos Offset(Direction direction)
    {
        switch (direction)
        {
        case Direction::North:
            return {0, -1};
        case Direction::East:
            return {1, 0};
        case Direction::South:
            return {0, 1};
        default:
            return {-1, 0};
        }
    }

    /**
     * @brief One value for each tile of a fixed-size grid
     *
     * Memory is taken in blocks of 32x32 tiles, and only for blocks that hold something other than
     * the default value, so a large and mostly empty map stays small.
     */
    template <typename T>
    class TileLayer
    {
    public:
        static constexpr int BlockSize = 32;

        TileLayer(int width, int height)
            : m_width(width), m_height(height), m_blocksAcross((width + BlockSize - 1) / BlockSize),
              m_blocks(static_cast<std::size_t>(m_blocksAcross) * ((height + BlockSize - 1) / BlockSize))
        {
        }

        int Width() const { return m_width; }
        int Height() const { return m_height; }
        bool Contains(TilePos at) const { return at.x >= 0 && at.y >= 0 && at.x < m_width && at.y < m_height; }

        /// The tile's value, or the default for a tile off the grid.
        T Get(TilePos at) const
        {
            if (!Contains(at))
            {
                return T{};
            }
            const auto &block = m_blocks[BlockIndex(at)];
            return block ? (*block)[IndexInBlock(at)] : T{};
        }

        /// Sets the tile's value. A tile off the grid is ignored.
        void Set(TilePos at, const T &value)
        {
            if (!Contains(at))
            {
                return;
            }
            auto &block = m_blocks[BlockIndex(at)];
            if (!block)
            {
                block = std::make_unique<std::array<T, BlockSize * BlockSize>>();
            }
            (*block)[IndexInBlock(at)] = value;
        }

        /// Calls visit(TilePos, const T &) for every tile in memory, block by block.
        template <typename Visit>
        void ForEachStored(Visit visit) const
        {
            for (std::size_t block = 0; block < m_blocks.size(); ++block)
            {
                if (!m_blocks[block])
                {
                    continue;
                }
                const int left = static_cast<int>(block % m_blocksAcross) * BlockSize;
                const int top = static_cast<int>(block / m_blocksAcross) * BlockSize;
                for (int i = 0; i < BlockSize * BlockSize; ++i)
                {
                    visit(TilePos{left + i % BlockSize, top + i / BlockSize}, (*m_blocks[block])[i]);
                }
            }
        }

    private:
        std::size_t BlockIndex(TilePos at) const
        {
            return static_cast<std::size_t>(at.y / BlockSize) * m_blocksAcross + at.x / BlockSize;
        }
        static std::size_t IndexInBlock(TilePos at)
        {
            return static_cast<std::size_t>(at.y % BlockSize) * BlockSize + at.x % BlockSize;
        }

        int m_width;
        int m_height;
        int m_blocksAcross;
        std::vector<std::unique_ptr<std::array<T, BlockSize * BlockSize>>> m_blocks;
    };
} // namespace imhotep::gridsim
