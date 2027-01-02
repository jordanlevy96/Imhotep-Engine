/**
 * @file GridSim.h
 * @brief Belts, miners, chests, makers and arms on a grid, moved in fixed steps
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
        std::uint32_t part = 0;  ///< Belt: its line. Else: its place in the list of its kind.
        std::uint32_t place = 0; ///< Belt: which tile of the line it is, counted from the start
    };

    /// Whether an edit was made, and if not, why.
    enum class EditResult : std::uint8_t
    {
        Done,
        OffGrid,     ///< Some of its tiles are outside the grid
        Occupied,    ///< Another piece is in the way
        Empty,       ///< There is no piece there
        UnknownType, ///< The catalog has no such type
        WrongRecipe  ///< This maker can't do it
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

    /// What a maker is doing.
    enum class MakerState : std::uint8_t
    {
        NoRecipe,
        Making,
        Waiting, ///< It needs more items
        Full     ///< Nobody takes out what it made
    };

    struct MakerInfo
    {
        RecipeID recipe = None;
        MakerState state = MakerState::NoRecipe;
        float progress = 0.0f; ///< Of what it is making, from 0 to 1
    };

    /// What an arm is doing.
    enum class ArmState : std::uint8_t
    {
        Waiting,  ///< Over the tile behind it, for something to take
        Bringing, ///< On its way over with an item
        Blocked,  ///< It has an item and nowhere to put it
        Returning
    };

    struct ArmInfo
    {
        ArmState state = ArmState::Waiting;
        ItemID item = None;  ///< In its hand
        float across = 0.0f; ///< Where its hand is: 0 over the tile it takes from, 1 over the one it gives to
    };

    /**
     * @brief The simulation
     *
     * Each Step() is one sixtieth of a second of game time. Whatever has nothing to do is asleep and
     * costs nothing: a miner between two items, a full belt that stands still, a maker at work, and
     * everything that waits for one of them.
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
        /// True if someone who walks can't be on the tile: anything but a belt stands there, or it is off the grid.
        bool IsInTheWay(TilePos at) const
        {
            const PieceID id = At(at);
            return id == NoPiece ? !m_tiles.Contains(at) : !IsBelt(id);
        }
        Deposit DepositAt(TilePos at) const { return m_deposits.Get(at); }

        /** @name What is in a chest or a maker
         * On any other tile they do nothing.
         */
        ///@{
        /// A maker takes only what its recipe needs. @return How many went in
        std::uint32_t PutIn(TilePos at, ItemID item, std::uint32_t count);
        /// From a maker, what it made goes first. Without enough left to go on, it stops. @return How many came out
        std::uint32_t TakeOut(TilePos at, ItemID item, std::uint32_t count);
        std::vector<ItemStack> Contents(TilePos at) const; ///< Also of an arm: the item in its hand
        /// How many of an item PutIn() would take.
        std::uint32_t RoomFor(TilePos at, ItemID item) const;
        /// How many of an item an arm could take out: of all that is in a chest, but from a maker only what it made.
        std::uint32_t Offers(TilePos at, ItemID item) const;
        ///@}

        /// Tells a maker what to make; None for nothing. What was in it for another recipe is added to @p left.
        EditResult SetRecipe(TilePos at, RecipeID recipe, std::vector<ItemStack> &left);
        MakerInfo MakerAt(TilePos at) const; ///< For a maker's tile
        ArmInfo ArmAt(TilePos at) const;     ///< For an arm's tile

        /// For a miner's tile; Empty on any other.
        MinerState StateOfMiner(TilePos at) const;
        /// How far a miner is with its next item, from 0 to 1.
        float MinerProgress(TilePos at) const;

        /// For a belt's tile: false while the items on it can't move. An empty belt runs.
        bool IsBeltRunning(TilePos at) const;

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
            std::size_t makers = 0;
            std::size_t makersAwake = 0;
            std::size_t arms = 0;
            std::size_t armsAwake = 0;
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
        /// Something that hands items on: a line at its end, a miner at its outlet, or an arm.
        struct Giver
        {
            enum class Kind : std::uint8_t
            {
                Line,
                Miner,
                Arm
            };
            Kind kind = Kind::Line;
            std::uint32_t id = 0;
            friend bool operator==(Giver a, Giver b) { return a.kind == b.kind && a.id == b.id; }
        };

        /// Where a giver that couldn't hand on its item, or an arm that has none, is listed to be woken.
        struct Waiting
        {
            enum class On : std::uint8_t
            {
                Nothing,   ///< Not waiting
                Neighbors, ///< Not listed: an edit next to it wakes it. An arm also for a chest or maker beside it.
                Line,      ///< Listed with the line `id`
                Chest,     ///< Listed with the chest `id`
                Maker      ///< Listed with the maker `id`
            };
            On on = On::Nothing;
            std::uint32_t id = 0;
            std::uint64_t travel = 0; ///< On a line: wake when its Travel() gets here
            bool forItem = false;     ///< On a line: it waits for an item to come by, not for room
            int near = 0;             ///< On a line: the distances, from nearest to furthest, at which an item
            int far = 0;              ///< or room is of use
        };

        struct Waiter
        {
            Giver giver;
            Waiting waiting;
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

        struct Maker
        {
            PieceID piece = NoPiece; ///< NoPiece for a number that isn't in use
            RecipeID recipe = None;
            std::uint64_t doneAt = 0;   ///< Step at which it has made something; 0 while it makes nothing
            std::vector<ItemStack> in;  ///< What it needs. Used up only when it is done, so nothing gets lost halfway.
            std::vector<ItemStack> out; ///< What it made, or can't use any more: for arms to take
            std::vector<Giver> waiters;
        };

        /// Empty and still, it looks for something to take. With an item and still, it looks for room.
        struct Arm
        {
            PieceID piece = NoPiece; ///< NoPiece for a number that isn't in use
            Waiting waiting;
            std::uint64_t doneAt = 0; ///< Step at which it gets to the other side; 0 while it stands still
            ItemID held = None;
        };

        /// What an arm can take now: an item, and on a belt its place in the line's order. If none, what to wait for.
        struct Takable
        {
            ItemID item = None;
            BeltLine::Found onBelt;
            Waiting waiting;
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
        float Progress(std::uint64_t doneAt, int steps) const;
        bool IsBelt(PieceID id) const { return id != NoPiece && TypeOf(id).kind == PieceKind::Belt; }

        // Steps
        void MoveLine(std::uint32_t id);
        void GiveFromLine(std::uint32_t id);
        void RunMiner(std::uint32_t id);
        void RunMaker(std::uint32_t id);
        void RunArm(std::uint32_t id);
        void TakeFromGround(std::uint32_t id);
        bool HasGround(const Piece &piece) const;
        bool GiveTo(Giver giver, TilePos to, ItemID item);
        bool GiveToBelt(Giver giver, PieceID belt, ItemID item);
        bool GiveToChest(Giver giver, PieceID chest, ItemID item);
        bool GiveToMaker(Giver giver, PieceID maker, ItemID item);
        bool OtherLineReady(std::uint32_t line, PieceID belt) const;

        // Makers and arms
        const Recipe *RecipeOf(const Maker &maker) const; ///< nullptr if it has none
        int HoldsOf(const Maker &maker) const { return TypeOf(maker.piece).holds; }
        std::uint32_t RoomIn(const Maker &maker, ItemID item) const; ///< How many more of an item it takes in
        bool HasAll(const Maker &maker) const;                        ///< Everything for one run
        bool IsFull(const Maker &maker) const;                        ///< Of what it made
        /// Gives a maker a recipe. What was in it for the one before stays inside, to be taken out.
        void UseRecipe(Maker &maker, RecipeID recipe);
        /// After a change in a maker: it looks again at what it can do, and so does whoever waits for it.
        void Changed(std::uint32_t maker);
        Takable FindTakable(const Arm &arm) const;
        Takable FindOnBelt(PieceID belt, PieceID target) const;
        bool Wants(PieceID target, ItemID item) const;
        void TakeFrom(TilePos from, const Takable &what);

        // Waiting and waking
        Waiting &WaitingOf(Giver giver);
        void Wait(Giver giver, Waiting waiting);
        void StopWaiting(Giver giver);
        void Wake(Giver giver);
        void WakeWaiters(Line &line, std::uint64_t travel);
        void WakeWaiters(std::vector<Giver> &waiters);
        /// A new item, or new room from a gap, is at these distances. Whoever waits for one of the kind wakes when it
        /// comes by.
        void WakeFor(Line &line, bool item, BeltLine::Stretch at);
        void WakeArmsAround(PieceID piece); ///< Those with an empty hand
        void WakeAround(TilePos at, TilePos size);

        /// Calls visit(PieceID) for the piece on each tile beside these. A large one can come up more than once.
        template <typename Visit>
        void ForEachAround(TilePos at, TilePos size, Visit visit) const
        {
            const auto look = [&](TilePos tile)
            {
                if (const PieceID id = m_tiles.Get(tile); id != NoPiece)
                {
                    visit(id);
                }
            };
            for (int x = 0; x < size.x; ++x)
            {
                look(at + TilePos{x, -1});
                look(at + TilePos{x, size.y});
            }
            for (int y = 0; y < size.y; ++y)
            {
                look(at + TilePos{-1, y});
                look(at + TilePos{size.x, y});
            }
        }

        // Belts and lines
        PieceID BeltBehind(PieceID belt) const;
        bool EntersAtStart(PieceID from, PieceID to) const;
        PieceID NextInLine(PieceID belt) const;     ///< NoPiece at the end of a line
        PieceID PreviousInLine(PieceID belt) const; ///< NoPiece at the start of a line
        static int DistanceOf(const Line &line, std::uint32_t place, int along);
        /// The part of its line that is on the belt's tile. ItemsIn() draws the same.
        BeltLine::Stretch PartOn(const Piece &belt) const;
        /// Takes apart every line that an edit of the tile can change. @p loose gets their belts.
        void TakeApartNear(TilePos at, std::vector<PieceID> &loose);
        /// Makes lines of loose belts. @p left gets the items that no longer fit.
        void PutTogether(std::vector<PieceID> &loose, std::vector<ItemStack> &left);
        void BuildLine(const std::vector<PieceID> &tiles, bool ring, std::vector<ItemStack> &left);
        static void AddUp(std::vector<ItemStack> &stacks, ItemID item, std::uint32_t count);
        static std::uint32_t CountOf(const std::vector<ItemStack> &stacks, ItemID item);
        /// @return How many there were to take, at most @p count
        static std::uint32_t TakeAway(std::vector<ItemStack> &stacks, ItemID item, std::uint32_t count);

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
        std::vector<Maker> m_makers;
        std::vector<Arm> m_arms;
        std::vector<std::uint32_t> m_freePieces;
        std::vector<std::uint32_t> m_freeLines;
        std::vector<std::uint32_t> m_freeMiners;
        std::vector<std::uint32_t> m_freeChests;
        std::vector<std::uint32_t> m_freeMakers;
        std::vector<std::uint32_t> m_freeArms;

        AwakeSet m_linesAwake;
        AwakeSet m_minersAwake;
        AwakeSet m_makersAwake;
        AwakeSet m_armsAwake;
        AlarmClock m_minerAlarms;
        AlarmClock m_makerAlarms;
        AlarmClock m_armAlarms;

        std::vector<std::vector<LooseItem>> m_looseItems; ///< By piece, only filled during an edit
    };
} // namespace imhotep::gridsim
