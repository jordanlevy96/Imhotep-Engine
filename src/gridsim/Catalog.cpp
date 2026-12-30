/** @file Catalog.cpp Item and piece types of a grid simulation. */
#include "gridsim/Catalog.h"

#include <algorithm>
#include <limits>

namespace imhotep::gridsim
{
    namespace
    {
        constexpr int MaxSide = 64;

        /// Shares an edge with the piece, without being part of it.
        bool IsBeside(const PieceType &type, TilePos tile)
        {
            const bool inColumns = tile.x >= 0 && tile.x < type.width;
            const bool inRows = tile.y >= 0 && tile.y < type.height;
            return (inColumns && (tile.y == -1 || tile.y == type.height)) ||
                   (inRows && (tile.x == -1 || tile.x == type.width));
        }

        std::string FindMistake(const PieceType &type)
        {
            if (type.width < 1 || type.height < 1 || type.width > MaxSide || type.height > MaxSide)
            {
                return "its size must be from 1 to " + std::to_string(MaxSide) + " tiles each way";
            }
            switch (type.kind)
            {
            case PieceKind::Belt:
                if (type.width != 1 || type.height != 1)
                {
                    return "a belt is one tile";
                }
                if (type.beltSpeed < 1 || ItemUnits % type.beltSpeed != 0)
                {
                    return "its speed must be a number of units per step that divides " + std::to_string(ItemUnits) +
                           ", so that a full belt moves without gaps";
                }
                return {};
            case PieceKind::Miner:
                if (type.mineSteps < 1)
                {
                    return "it must take at least one step to get an item";
                }
                return IsBeside(type, type.outlet) ? std::string{} : "its outlet must be a tile beside it";
            case PieceKind::Chest:
                return type.capacity >= 1 ? std::string{} : "it must have room for at least one item";
            }
            return "unknown kind";
        }
    } // namespace

    ItemID Catalog::AddItem(const std::string &name, std::string &error)
    {
        if (name.empty() || FindItem(name) != None)
        {
            error = name.empty() ? "an item needs a name" : "there is already an item called '" + name + "'";
            return None;
        }
        if (m_items.size() >= std::numeric_limits<ItemID>::max())
        {
            error = "too many items";
            return None;
        }
        m_items.push_back(name);
        return static_cast<ItemID>(m_items.size());
    }

    TypeID Catalog::AddPiece(const PieceType &type, std::string &error)
    {
        if (type.name.empty() || FindPiece(type.name) != None)
        {
            error = type.name.empty() ? "a piece needs a name" : "there is already a piece called '" + type.name + "'";
            return None;
        }
        const std::string mistake = FindMistake(type);
        if (!mistake.empty())
        {
            error = "'" + type.name + "': " + mistake;
            return None;
        }
        if (m_pieces.size() >= std::numeric_limits<TypeID>::max())
        {
            error = "too many pieces";
            return None;
        }
        m_pieces.push_back(type);
        return static_cast<TypeID>(m_pieces.size());
    }

    ItemID Catalog::FindItem(const std::string &name) const
    {
        const auto found = std::find(m_items.begin(), m_items.end(), name);
        return found == m_items.end() ? None : static_cast<ItemID>(found - m_items.begin() + 1);
    }

    TypeID Catalog::FindPiece(const std::string &name) const
    {
        const auto found = std::find_if(m_pieces.begin(), m_pieces.end(),
                                        [&name](const PieceType &type) { return type.name == name; });
        return found == m_pieces.end() ? None : static_cast<TypeID>(found - m_pieces.begin() + 1);
    }

    TilePos FootprintSize(const PieceType &type, Direction turn)
    {
        const bool sideways = turn == Direction::East || turn == Direction::West;
        return sideways ? TilePos{type.height, type.width} : TilePos{type.width, type.height};
    }

    TilePos TurnedTile(const PieceType &type, TilePos tile, Direction turn)
    {
        switch (turn)
        {
        case Direction::East:
            return {type.height - 1 - tile.y, tile.x};
        case Direction::South:
            return {type.width - 1 - tile.x, type.height - 1 - tile.y};
        case Direction::West:
            return {tile.y, type.width - 1 - tile.x};
        default:
            return tile;
        }
    }
} // namespace imhotep::gridsim
