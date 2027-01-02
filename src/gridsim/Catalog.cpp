/** @file Catalog.cpp Items, recipes and piece types of a grid simulation. */
#include "gridsim/Catalog.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace imhotep::gridsim
{
    namespace
    {
        constexpr int MaxSide = 64;
        // Together they keep every count in a maker far below what fits in 32 bits.
        constexpr std::uint32_t MaxInRecipe = 10000;
        constexpr int MaxHolds = 1000;

        /// The number of the entry with this name, from 1, or None
        template <typename T, typename NameOf>
        std::uint16_t Find(const std::vector<T> &entries, const std::string &name, NameOf nameOf)
        {
            const auto found =
                std::find_if(entries.begin(), entries.end(), [&](const T &entry) { return nameOf(entry) == name; });
            return found == entries.end() ? None : static_cast<std::uint16_t>(found - entries.begin() + 1);
        }

        /// One side of a recipe. It can take nothing, for what grows or is pumped up by itself.
        std::string FindMistake(const std::vector<ItemStack> &stacks, const Catalog &catalog, const std::string &side)
        {
            if (stacks.empty() && side == "give")
            {
                return "it must give at least one item";
            }
            for (std::size_t i = 0; i < stacks.size(); ++i)
            {
                if (!catalog.HasItem(stacks[i].item))
                {
                    return "it " + side + "s an item that doesn't exist";
                }
                if (stacks[i].count < 1 || stacks[i].count > MaxInRecipe)
                {
                    return "it must " + side + " from 1 to " + std::to_string(MaxInRecipe) + " of an item";
                }
                if (i > 0 && stacks[i].item == stacks[i - 1].item)
                {
                    return "it " + side + "s the same item twice";
                }
            }
            return {};
        }

        /// Shares an edge with the piece, without being part of it.
        bool IsBeside(const PieceType &type, TilePos tile)
        {
            const bool inColumns = tile.x >= 0 && tile.x < type.width;
            const bool inRows = tile.y >= 0 && tile.y < type.height;
            return (inColumns && (tile.y == -1 || tile.y == type.height)) ||
                   (inRows && (tile.x == -1 || tile.x == type.width));
        }

        std::string FindMistake(const PieceType &type, const Catalog &catalog)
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
            case PieceKind::Maker:
                if (type.recipes.empty() || !std::all_of(type.recipes.begin(), type.recipes.end(),
                                                         [&catalog](RecipeID id) { return catalog.HasRecipe(id); }))
                {
                    return "it needs at least one recipe, and each must exist";
                }
                if (type.holds < 1 || type.holds > MaxHolds)
                {
                    return "it must hold items for 1 to " + std::to_string(MaxHolds) + " runs";
                }
                return {};
            case PieceKind::Arm:
                if (type.width != 1 || type.height != 1)
                {
                    return "an arm is one tile";
                }
                return type.armSteps >= 2 ? std::string{} : "it must take at least two steps to go over and back";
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

    RecipeID Catalog::AddRecipe(Recipe recipe, std::string &error)
    {
        if (recipe.name.empty() || FindRecipe(recipe.name) != None)
        {
            error = recipe.name.empty() ? "a recipe needs a name"
                                        : "there is already a recipe called '" + recipe.name + "'";
            return None;
        }
        // Scripts give them in no order at all, and every run must be the same.
        for (std::vector<ItemStack> *side : {&recipe.takes, &recipe.gives})
        {
            std::sort(side->begin(), side->end(),
                      [](const ItemStack &a, const ItemStack &b) { return a.item < b.item; });
        }
        std::string mistake = FindMistake(recipe.takes, *this, "take");
        mistake = mistake.empty() ? FindMistake(recipe.gives, *this, "give") : mistake;
        mistake = mistake.empty() && recipe.steps < 1 ? "it must take at least one step" : mistake;
        if (!mistake.empty())
        {
            error = "recipe '" + recipe.name + "': " + mistake;
            return None;
        }
        if (m_recipes.size() >= std::numeric_limits<RecipeID>::max())
        {
            error = "too many recipes";
            return None;
        }
        m_recipes.push_back(std::move(recipe));
        return static_cast<RecipeID>(m_recipes.size());
    }

    TypeID Catalog::AddPiece(const PieceType &type, std::string &error)
    {
        if (type.name.empty() || FindPiece(type.name) != None)
        {
            error = type.name.empty() ? "a piece needs a name" : "there is already a piece called '" + type.name + "'";
            return None;
        }
        const std::string mistake = FindMistake(type, *this);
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
        return Find(m_items, name, [](const std::string &item) -> const std::string & { return item; });
    }

    RecipeID Catalog::FindRecipe(const std::string &name) const
    {
        return Find(m_recipes, name, [](const Recipe &recipe) -> const std::string & { return recipe.name; });
    }

    TypeID Catalog::FindPiece(const std::string &name) const
    {
        return Find(m_pieces, name, [](const PieceType &type) -> const std::string & { return type.name; });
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
