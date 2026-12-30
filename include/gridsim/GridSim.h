/**
 * @file GridSim.h
 * @brief Belts, miners and chests on a grid, moved in fixed steps
 *
 * A simulation of its own: it uses no other part of the engine, draws nothing, and any number of them
 * can exist at once. It works in whole numbers and in a fixed order, so the same start and the same
 * edits always give the same result.
 */

#pragma once

#include "gridsim/BeltLine.h"
#include "gridsim/Catalog.h"
#include "gridsim/Grid.h"
#include "gridsim/Schedule.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace imhotep::gridsim
{
    using PieceID = std::uint32_t; ///< Number of a placed piece, from 1. Reused after the piece is removed.
    constexpr PieceID NoPiece = 0;

    /// A number of items of one kind.
    struct ItemStack
    {
        ItemID item = None;
        std::uint32_t count = 0;
    };

    /// What lies in the ground on a tile.
    struct Deposit
    {
        static constexpr std::uint32_t Endless = std::numeric_limits<std::uint32_t>::max();
        ItemID item = None;
        std::uint32_t amount = 0;
    };

    /// A piece on the grid.
    struct Piece
    {
        TilePos at; ///< Its north-west tile
        TypeID type = None;
        Direction turn = Direction::North;
        std::uint32_t part = 0;  ///< Belt: its line. Else: its place in the list of miners or chests.
        std::uint32_t place = 0; ///< Belt: which tile of the line it is, counted from the start
    };

    /// Whether an edit was made, and if not, why.
    enum class EditResult : std::uint8_t
    {
        Done,
        OffGrid,    ///< Some of its tiles are outside the grid
        Occupied,   ///< Another piece is in the way
        Empty,      ///< There is no piece there
        UnknownType ///< The catalog has no such type
    };

    /// One item on a belt, for drawing.
    struct BeltItem
    {
        float x = 0.0f; ///< In tiles; a tile's middle is at its position plus one half
        float y = 0.0f;
        ItemID item = None;
    };

    /// What a miner is doing.
    enum class MinerState : std::uint8_t
    {
        Mining,
        Blocked, ///< It has an item and nowhere to put it
        Empty    ///< Nothing left to mine
    };

    /**
     * @brief The simulation
     *
     * Each Step() is one sixtieth of a second of game time. Belts, miners and chests that have nothing
     * to do are asleep and cost nothing: a miner between two items, a full belt that stands still, and
     * everything that waits for it.
     */
    class GridSim
    {
    public:
        static constexpr int MaxSide = 20000; ///< Tiles from side to side

        GridSim(std::shared_ptr<const Catalog> catalog, int width, int height);

        const Catalog &Types() const { return *m_catalog; }
        int Width() const { return m_tiles.Width(); }
        int Height() const { return m_tiles.Height(); }

        /// Moves everything on by one step.
        void Step();
        std::uint64_t StepsRun() const { return m_step; }

        /** @name Edits
         * Between two steps. A piece bigger than one tile takes the tiles to the east and south of the
         * one it is placed on. Where belts are split or turned, items that no longer fit are added to @p left.
         */
        ///@{
        EditResult CanPlace(TypeID type, TilePos at, Direction turn) const;
        EditResult Place(TypeID type, TilePos at, Direction turn, std::vector<ItemStack> &left);

        /// Turns a piece where it stands: its north-west tile stays the same.
        EditResult Turn(TilePos at, Direction turn, std::vector<ItemStack> &left);

        /// Takes a piece away. The items in or on it are added to @p left.
        EditResult Remove(TilePos at, std::vector<ItemStack> &left);

        void SetDeposit(TilePos at, Deposit deposit);
        ///@}

        /// The piece on a tile, or NoPiece.
        PieceID At(TilePos at) const { return m_tiles.Get(at); }
        const Piece &Get(PieceID id) const { return m_pieces[id]; }
        /// True if someone who walks can't be on the tile: a miner or chest stands there, or it is off the grid.
        bool IsInTheWay(TilePos at) const
        {
            const PieceID id = At(at);
            return id == NoPiece ? !m_tiles.Contains(at) : !IsBelt(id);
        }
        Deposit DepositAt(TilePos at) const { return m_deposits.Get(at); }

        /** @name Chests
         * For a chest's tile. On any other tile they do nothing.
         */
        ///@{
        std::uint32_t PutIn(TilePos at, ItemID item, std::uint32_t count);   ///< @return How many went in
        std::uint32_t TakeOut(TilePos at, ItemID item, std::uint32_t count); ///< @return How many came out
        std::vector<ItemStack> Contents(TilePos at) const;
        ///@}

        /// For a miner's tile; Empty on any other.
        MinerState StateOfMiner(TilePos at) const;
        /// How far a miner is with its next item, from 0 to 1.
        float MinerProgress(TilePos at) const;

        /// Items on the belts in a rectangle of tiles, for drawing. Adds to @p items.
        void ItemsIn(TilePos northWest, TilePos southEast, std::vector<BeltItem> &items) const;

        /// How much there is, and how much of it has something to do in the next step.
        struct Counts
        {
            std::size_t belts = 0;
            std::size_t lines = 0;
            std::size_t linesAwake = 0;
            std::size_t miners = 0;
            std::size_t minersAwake = 0;
            std::size_t chests = 0;
            std::size_t itemsOnBelts = 0;
        };
        Counts Count() const;

        /**
         * @brief The whole state as bytes: load it and it goes on exactly as this one would
         *
         * The same state gives the same bytes on every machine. Types are saved by name.
         */
        std::string Save() const;

        /**
         * @brief Makes a simulation from what Save() gave
         * @param catalog Today's types. Their numbers may have changed since; a type that the grid uses must still
         * exist.
         * @param error Says why it can't be loaded
         * @return nullptr if the bytes are damaged or don't fit the catalog
         */
        static std::unique_ptr<GridSim> Load(std::shared_ptr<const Catalog> catalog, const std::string &saved,
                                             std::string &error);

        /// Makes everything try again in the next step. That never changes what happens, only what it costs:
        /// a test compares a run that calls this on every step with one that lets things sleep.
        void WakeAll();

        /// Checks the simulation's own bookkeeping. @return What is wrong, or an empty string
        std::string FindMistake() const;

    private:
        /// Something that hands items on: a line at its end, or a miner at its outlet.
        struct Giver
        {
            bool isLine = false;
            std::uint32_t id = 0;
            friend bool operator==(Giver a, Giver b) { return a.isLine == b.isLine && a.id == b.id; }
        };

        /// Where a giver that couldn't hand on its item is listed, to be woken.
        struct Waiting
        {
            enum class On : std::uint8_t
            {
                Nothing, ///< Not waiting
                Edit,    ///< No place to give to; an edit next to it wakes it
                Line,    ///< Listed with the line `id`
                Chest    ///< Listed with the chest `id`
            };
            On on = On::Nothing;
            std::uint32_t id = 0;
            std::uint64_t travel = 0; ///< On a line: wake when its Travel() gets here
        };

        struct Waiter
        {
            Giver giver;
            std::uint64_t travel = 0;
        };

        struct Line
        {
            BeltLine belt;
            std::vector<PieceID> tiles; ///< From start to end. Empty for a number that isn't in use.
            Waiting waiting;
            bool giveWay = false; ///< It was last to join a belt that another line joins at the same tile
            std::uint64_t nextWake = BeltLine::Never; ///< Smallest travel in waiters
            std::vector<Waiter> waiters;
        };

        struct Miner
        {
            PieceID piece = NoPiece; ///< NoPiece for a number that isn't in use
            Waiting waiting;
            std::uint64_t doneAt = 0;   ///< Step at which it has its next item; 0 while it isn't mining
            ItemID held = None;         ///< Waits to go out
            std::uint32_t nextTile = 0; ///< Tile of its footprint it takes from next
        };

        struct Chest
        {
            PieceID piece = NoPiece; ///< NoPiece for a number that isn't in use
            std::uint32_t total = 0;
            std::vector<ItemStack> contents;
            std::vector<Giver> waiters;
        };

        /// An item with its place on one tile of a belt, while lines are taken apart and put together.
        struct LooseItem
        {
            int place = 0; ///< Units from where the belt enters the tile
            ItemID item = None;
        };

        /// An item stops with its middle half an item before the end of the belt, not on the edge.
        static constexpr int EndMargin = ItemUnits / 2;
        /// Piece::part of a belt that is in no line, during an edit.
        static constexpr std::uint32_t Loose = std::numeric_limits<std::uint32_t>::max();

        const PieceType &TypeOf(PieceID id) const { return m_catalog->Piece(m_pieces[id].type); }
        bool IsBelt(PieceID id) const { return id != NoPiece && TypeOf(id).kind == PieceKind::Belt; }

        // Steps
        void MoveLine(std::uint32_t id);
        void GiveFromLine(std::uint32_t id);
        void RunMiner(std::uint32_t id);
        void TakeFromGround(std::uint32_t id);
        bool HasGround(const Piece &piece) const;
        bool GiveTo(Giver giver, TilePos to, ItemID item);
        bool GiveToBelt(Giver giver, PieceID belt, ItemID item);
        bool GiveToChest(Giver giver, PieceID chest, ItemID item);
        bool OtherLineReady(std::uint32_t line, PieceID belt) const;

        // Waiting and waking
        Waiting &WaitingOf(Giver giver);
        void Wait(Giver giver, Waiting waiting);
        void StopWaiting(Giver giver);
        void Wake(Giver giver);
        void WakeWaiters(Line &line, std::uint64_t travel);
        void WakeWaiters(Chest &chest);
        void WakeAround(TilePos at, TilePos size);

        // Belts and lines
        PieceID BeltBehind(PieceID belt) const;
        bool EntersAtStart(PieceID from, PieceID to) const;
        PieceID NextInLine(PieceID belt) const;     ///< NoPiece at the end of a line
        PieceID PreviousInLine(PieceID belt) const; ///< NoPiece at the start of a line
        static int DistanceOf(const Line &line, std::uint32_t place, int along);
        /// Takes apart every line that an edit of the tile can change. @p loose gets their belts.
        void TakeApartNear(TilePos at, std::vector<PieceID> &loose);
        /// Makes lines of loose belts. @p left gets the items that no longer fit.
        void PutTogether(std::vector<PieceID> &loose, std::vector<ItemStack> &left);
        void BuildLine(const std::vector<PieceID> &tiles, bool ring, std::vector<ItemStack> &left);
        static void AddUp(std::vector<ItemStack> &stacks, ItemID item, std::uint32_t count);

        /// Can the piece @p self (NoPiece for a new one) stand there?
        EditResult CheckTiles(const PieceType &type, TilePos at, Direction turn, PieceID self) const;
        void SetTiles(const Piece &piece, PieceID value);

        std::shared_ptr<const Catalog> m_catalog;
        std::uint64_t m_step = 0;
        TileLayer<PieceID> m_tiles;
        TileLayer<Deposit> m_deposits;

        // Numbers of removed entries are kept in the free lists and used again.
        std::vector<Piece> m_pieces; ///< Entry 0 stands for "no piece"
        std::vector<Line> m_lines;
        std::vector<Miner> m_miners;
        std::vector<Chest> m_chests;
        std::vector<std::uint32_t> m_freePieces;
        std::vector<std::uint32_t> m_freeLines;
        std::vector<std::uint32_t> m_freeMiners;
        std::vector<std::uint32_t> m_freeChests;

        AwakeSet m_linesAwake;
        AwakeSet m_minersAwake;
        AlarmClock m_minerAlarms;

        std::vector<std::vector<LooseItem>> m_looseItems; ///< By piece, only filled during an edit
    };
} // namespace imhotep::gridsim
