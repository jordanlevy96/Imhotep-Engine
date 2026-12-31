/**
 * @file Catalog.h
 * @brief What kinds of items and pieces a grid simulation can hold
 */

#pragma once

#include "gridsim/Grid.h"

#include <cstdint>
#include <string>
#include <vector>

namespace imhotep::gridsim
{
    /// Distance along a belt is counted in whole units, so every run gives the same result.
    constexpr int TileUnits = 240;
    /// The room one item takes on a belt: four items fit on a tile.
    constexpr int ItemUnits = 60;
    /// Steps in a second at normal speed.
    constexpr int StepsPerSecond = 60;

    using ItemID = std::uint16_t;   ///< Number of an item type in its Catalog, from 1
    using TypeID = std::uint16_t;   ///< Number of a piece type in its Catalog, from 1
    using RecipeID = std::uint16_t; ///< Number of a recipe in its Catalog, from 1
    constexpr std::uint16_t None = 0;

    /// What a piece does. A new kind of machine starts with a new value here and its step in GridSim.
    enum class PieceKind : std::uint8_t
    {
        Belt,  ///< Carries items the way it faces, and hands them to what is in front of it
        Miner, ///< Takes items from the deposits under it and puts them on the tile at its outlet
        Chest, ///< Holds items
        Maker, ///< Turns items into others, as its recipe says
        Arm    ///< Takes items from the tile behind it to the tile in front of it, one at a time
    };

    /// A number of items of one kind.
    struct ItemStack
    {
        ItemID item = None;
        std::uint32_t count = 0;
    };

    /// What a maker turns into what, and how long it takes.
    struct Recipe
    {
        std::string name;
        std::vector<ItemStack> takes; ///< In the catalog in the order of the items' numbers, however they were given
        std::vector<ItemStack> gives;
        int steps = 0;
    };

    /**
     * @brief The numbers that describe one kind of piece
     *
     * Sizes and places are for a piece that faces north. Turning the piece turns them with it.
     */
    struct PieceType
    {
        std::string name;
        PieceKind kind = PieceKind::Belt;
        int width = 1;  ///< Tiles from west to east
        int height = 1; ///< Tiles from north to south

        int beltSpeed = 0;     ///< Belt: units an item moves in one step. Must divide ItemUnits.
        int mineSteps = 0;     ///< Miner: steps it takes to get one item
        TilePos outlet{0, -1}; ///< Miner: tile beside the piece that gets the items, counted from its north-west tile
        int capacity = 0;      ///< Chest: how many items fit
        std::vector<RecipeID> recipes; ///< Maker: what it can do. One that can do only one thing starts with it.
        int holds =
            2; ///< Maker: it takes in items for this many runs of its recipe, and stops when it has made as many
        int armSteps = 0; ///< Arm: steps it takes to bring one item over and come back
    };

    /**
     * @brief The items, recipes and piece types of a game
     *
     * Fill it once, then share it between simulations. Types can't be changed or removed.
     */
    class Catalog
    {
    public:
        /// @return The new item's number, or None with the reason in @p error
        ItemID AddItem(const std::string &name, std::string &error);

        /// Its items must be there already. @return The new recipe's number, or None with the reason in @p error
        RecipeID AddRecipe(Recipe recipe, std::string &error);

        /// Its recipes must be there already. @return The new type's number, or None with the reason in @p error
        TypeID AddPiece(const PieceType &type, std::string &error);

        ItemID FindItem(const std::string &name) const;     ///< None if there is no such item
        TypeID FindPiece(const std::string &name) const;    ///< None if there is no such piece type
        RecipeID FindRecipe(const std::string &name) const; ///< None if there is no such recipe

        bool HasItem(ItemID id) const { return id != None && id <= m_items.size(); }
        bool HasPiece(TypeID id) const { return id != None && id <= m_pieces.size(); }
        bool HasRecipe(RecipeID id) const { return id != None && id <= m_recipes.size(); }
        const std::string &ItemName(ItemID id) const { return m_items[id - 1]; }
        const PieceType &Piece(TypeID id) const { return m_pieces[id - 1]; }
        const Recipe &GetRecipe(RecipeID id) const { return m_recipes[id - 1]; }
        std::size_t ItemCount() const { return m_items.size(); }
        std::size_t PieceCount() const { return m_pieces.size(); }
        std::size_t RecipeCount() const { return m_recipes.size(); }

    private:
        std::vector<std::string> m_items;
        std::vector<Recipe> m_recipes;
        std::vector<PieceType> m_pieces;
    };

    /// Width and height of a piece as it stands, after its turn.
    TilePos FootprintSize(const PieceType &type, Direction turn);

    /// Where a tile given for the north-facing piece ends up, counted from the turned piece's north-west tile.
    TilePos TurnedTile(const PieceType &type, TilePos tile, Direction turn);
} // namespace imhotep::gridsim
