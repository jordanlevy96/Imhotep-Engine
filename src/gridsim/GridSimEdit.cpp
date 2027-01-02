/** @file GridSimEdit.cpp Placing, turning and removing pieces of a grid simulation, and joining belts to lines. */
#include "gridsim/GridSim.h"

#include <algorithm>
#include <cstdlib>

namespace imhotep::gridsim
{
    namespace
    {
        /// A number for a new entry: a free one, or one more at the end of the list.
        template <typename T>
        std::uint32_t TakeNumber(std::vector<T> &entries, std::vector<std::uint32_t> &free)
        {
            if (free.empty())
            {
                entries.emplace_back();
                return static_cast<std::uint32_t>(entries.size() - 1);
            }
            const std::uint32_t number = free.back();
            free.pop_back();
            return number;
        }
    } // namespace

    // ------------------------------------------------------------------------
    // Edits
    // ------------------------------------------------------------------------

    EditResult GridSim::CheckTiles(const PieceType &type, TilePos at, Direction turn, PieceID self) const
    {
        const TilePos size = FootprintSize(type, turn);
        if (!m_tiles.Contains(at) || !m_tiles.Contains(at + size + TilePos{-1, -1}))
        {
            return EditResult::OffGrid;
        }
        for (int i = 0; i < size.x * size.y; ++i)
        {
            const PieceID there = m_tiles.Get(at + TilePos{i % size.x, i / size.x});
            if (there != NoPiece && there != self)
            {
                return EditResult::Occupied;
            }
        }
        return EditResult::Done;
    }

    void GridSim::SetTiles(const Piece &piece, PieceID value)
    {
        const TilePos size = FootprintSize(m_catalog->Piece(piece.type), piece.turn);
        for (int i = 0; i < size.x * size.y; ++i)
        {
            m_tiles.Set(piece.at + TilePos{i % size.x, i / size.x}, value);
        }
    }

    EditResult GridSim::CanPlace(TypeID type, TilePos at, Direction turn) const
    {
        return m_catalog->HasPiece(type) ? CheckTiles(m_catalog->Piece(type), at, turn, NoPiece)
                                         : EditResult::UnknownType;
    }

    EditResult GridSim::Place(TypeID typeID, TilePos at, Direction turn, std::vector<ItemStack> &left)
    {
        const EditResult check = CanPlace(typeID, at, turn);
        if (check != EditResult::Done)
        {
            return check;
        }
        const PieceType &type = m_catalog->Piece(typeID);
        std::vector<PieceID> loose;
        if (type.kind == PieceKind::Belt)
        {
            TakeApartNear(at, loose);
        }

        const PieceID id = TakeNumber(m_pieces, m_freePieces);
        m_looseItems.resize(m_pieces.size());
        Piece &piece = m_pieces[id];
        piece = {at, typeID, turn, 0, 0};
        SetTiles(piece, id);

        switch (type.kind)
        {
        case PieceKind::Belt:
            piece.part = Loose;
            loose.push_back(id);
            PutTogether(loose, left);
            break;
        case PieceKind::Miner:
            piece.part = TakeNumber(m_miners, m_freeMiners);
            m_miners[piece.part] = {};
            m_miners[piece.part].piece = id;
            m_minersAwake.Resize(m_miners.size());
            m_minersAwake.Add(piece.part);
            break;
        case PieceKind::Chest:
            piece.part = TakeNumber(m_chests, m_freeChests);
            m_chests[piece.part] = {};
            m_chests[piece.part].piece = id;
            break;
        case PieceKind::Maker:
            piece.part = TakeNumber(m_makers, m_freeMakers);
            m_makers[piece.part] = {};
            m_makers[piece.part].piece = id;
            m_makersAwake.Resize(m_makers.size());
            if (type.recipes.size() == 1)
            {
                UseRecipe(m_makers[piece.part], type.recipes.front());
                m_makersAwake.Add(piece.part); // Its recipe may need nothing.
            }
            break;
        case PieceKind::Arm:
            piece.part = TakeNumber(m_arms, m_freeArms);
            m_arms[piece.part] = {};
            m_arms[piece.part].piece = id;
            m_armsAwake.Resize(m_arms.size());
            m_armsAwake.Add(piece.part);
            break;
        }
        WakeAround(at, FootprintSize(type, turn));
        return EditResult::Done;
    }

    EditResult GridSim::Turn(TilePos at, Direction turn, std::vector<ItemStack> &left)
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece)
        {
            return EditResult::Empty;
        }
        Piece &piece = m_pieces[id];
        if (piece.turn == turn)
        {
            return EditResult::Done;
        }
        const PieceType &type = TypeOf(id);
        const EditResult check = CheckTiles(type, piece.at, turn, id);
        if (check != EditResult::Done)
        {
            return check;
        }
        if (type.kind == PieceKind::Belt)
        {
            std::vector<PieceID> loose;
            TakeApartNear(piece.at, loose);
            piece.turn = turn;
            PutTogether(loose, left);
            WakeAround(piece.at, {1, 1});
            return EditResult::Done;
        }
        const TilePos sizeBefore = FootprintSize(type, piece.turn);
        SetTiles(piece, NoPiece);
        piece.turn = turn;
        SetTiles(piece, id);
        if (type.kind == PieceKind::Miner || type.kind == PieceKind::Arm)
        {
            const Giver self{type.kind == PieceKind::Miner ? Giver::Kind::Miner : Giver::Kind::Arm, piece.part};
            StopWaiting(self);
            Wake(self);
        }
        WakeAround(piece.at, sizeBefore);
        WakeAround(piece.at, FootprintSize(type, turn));
        return EditResult::Done;
    }

    EditResult GridSim::Remove(TilePos at, std::vector<ItemStack> &left)
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece)
        {
            return EditResult::Empty;
        }
        const Piece piece = m_pieces[id];
        const PieceType &type = TypeOf(id);
        switch (type.kind)
        {
        case PieceKind::Belt:
        {
            std::vector<PieceID> loose;
            TakeApartNear(at, loose);
            loose.erase(std::find(loose.begin(), loose.end(), id));
            for (const LooseItem &item : m_looseItems[id])
            {
                AddUp(left, item.item, 1);
            }
            m_looseItems[id].clear();
            SetTiles(piece, NoPiece);
            PutTogether(loose, left);
            break;
        }
        case PieceKind::Miner:
        {
            StopWaiting({Giver::Kind::Miner, piece.part});
            if (m_miners[piece.part].held != None)
            {
                AddUp(left, m_miners[piece.part].held, 1);
            }
            m_miners[piece.part] = {};
            m_minersAwake.Remove(piece.part);
            m_freeMiners.push_back(piece.part);
            SetTiles(piece, NoPiece);
            break;
        }
        case PieceKind::Chest:
        {
            Chest &chest = m_chests[piece.part];
            WakeWaiters(chest.waiters);
            for (const ItemStack &stack : chest.contents)
            {
                AddUp(left, stack.item, stack.count);
            }
            chest = {};
            m_freeChests.push_back(piece.part);
            SetTiles(piece, NoPiece);
            break;
        }
        case PieceKind::Maker:
        {
            Maker &maker = m_makers[piece.part];
            WakeWaiters(maker.waiters);
            for (const auto *stacks : {&maker.in, &maker.out})
            {
                for (const ItemStack &stack : *stacks)
                {
                    AddUp(left, stack.item, stack.count);
                }
            }
            maker = {};
            m_makersAwake.Remove(piece.part);
            m_freeMakers.push_back(piece.part);
            SetTiles(piece, NoPiece);
            break;
        }
        case PieceKind::Arm:
        {
            StopWaiting({Giver::Kind::Arm, piece.part});
            if (m_arms[piece.part].held != None)
            {
                AddUp(left, m_arms[piece.part].held, 1);
            }
            m_arms[piece.part] = {};
            m_armsAwake.Remove(piece.part);
            m_freeArms.push_back(piece.part);
            SetTiles(piece, NoPiece);
            break;
        }
        }
        m_pieces[id] = {};
        m_freePieces.push_back(id);
        WakeAround(piece.at, FootprintSize(type, piece.turn));
        return EditResult::Done;
    }

    EditResult GridSim::SetRecipe(TilePos at, RecipeID recipe, std::vector<ItemStack> &left)
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || TypeOf(id).kind != PieceKind::Maker)
        {
            return EditResult::Empty;
        }
        const auto &recipes = TypeOf(id).recipes;
        if (recipe != None && std::find(recipes.begin(), recipes.end(), recipe) == recipes.end())
        {
            return EditResult::WrongRecipe;
        }
        Maker &maker = m_makers[m_pieces[id].part];
        if (maker.recipe == recipe)
        {
            return EditResult::Done;
        }
        for (auto *stacks : {&maker.in, &maker.out})
        {
            for (const ItemStack &stack : *stacks)
            {
                AddUp(left, stack.item, stack.count);
            }
            stacks->clear();
        }
        UseRecipe(maker, recipe);
        Changed(m_pieces[id].part);
        return EditResult::Done;
    }

    void GridSim::SetDeposit(TilePos at, Deposit deposit)
    {
        const bool empty = deposit.amount == 0 || !m_catalog->HasItem(deposit.item);
        m_deposits.Set(at, empty ? Deposit{} : deposit);
        const PieceID id = m_tiles.Get(at);
        if (id != NoPiece && TypeOf(id).kind == PieceKind::Miner)
        {
            Wake({Giver::Kind::Miner, m_pieces[id].part});
        }
    }

    /// Everything beside these tiles tries again to hand on what it holds, or to take something.
    void GridSim::WakeAround(TilePos at, TilePos size)
    {
        ForEachAround(at, size,
                      [this](PieceID id)
                      {
                          Giver giver{Giver::Kind::Line, m_pieces[id].part};
                          switch (TypeOf(id).kind)
                          {
                          case PieceKind::Belt:
                              break;
                          case PieceKind::Miner:
                              giver.kind = Giver::Kind::Miner;
                              break;
                          case PieceKind::Arm:
                              giver.kind = Giver::Kind::Arm;
                              break;
                          case PieceKind::Chest:
                          case PieceKind::Maker:
                              return; // They hand on nothing by themselves.
                          }
                          StopWaiting(giver);
                          Wake(giver);
                      });
    }

    // ------------------------------------------------------------------------
    // Belts and lines
    // ------------------------------------------------------------------------

    /// The belt whose items enter this one at its start: the one right behind it, or else the only one
    /// that comes in from a side, which makes a curve. Others join in the middle of the tile.
    PieceID GridSim::BeltBehind(PieceID belt) const
    {
        const Piece &piece = m_pieces[belt];
        const auto comesFrom = [&](Direction side)
        {
            const PieceID id = m_tiles.Get(piece.at + Offset(side));
            return IsBelt(id) && m_pieces[id].turn == Opposite(side) ? id : NoPiece;
        };
        if (const PieceID straight = comesFrom(Opposite(piece.turn)); straight != NoPiece)
        {
            return straight;
        }
        const PieceID left = comesFrom(Turned(piece.turn, 3));
        const PieceID right = comesFrom(Turned(piece.turn, 1));
        return left != NoPiece && right != NoPiece ? NoPiece : std::max(left, right);
    }

    bool GridSim::EntersAtStart(PieceID from, PieceID to) const
    {
        return BeltBehind(to) == from;
    }

    PieceID GridSim::PreviousInLine(PieceID belt) const
    {
        const PieceID behind = BeltBehind(belt);
        return behind != NoPiece && m_pieces[behind].type == m_pieces[belt].type ? behind : NoPiece;
    }

    PieceID GridSim::NextInLine(PieceID belt) const
    {
        const PieceID ahead = m_tiles.Get(m_pieces[belt].at + Offset(m_pieces[belt].turn));
        return IsBelt(ahead) && PreviousInLine(ahead) == belt ? ahead : NoPiece;
    }

    void GridSim::TakeApartNear(TilePos at, std::vector<PieceID> &loose)
    {
        // What a tile holds decides which belt its neighbors take as the one behind them. So the ends of
        // every joint that can change are at most two tiles away.
        constexpr int Reach = 2;
        for (int y = -Reach; y <= Reach; ++y)
        {
            for (int x = -Reach + std::abs(y); x <= Reach - std::abs(y); ++x)
            {
                const PieceID near = m_tiles.Get(at + TilePos{x, y});
                if (!IsBelt(near) || m_pieces[near].part == Loose)
                {
                    continue;
                }
                const std::uint32_t id = m_pieces[near].part;
                Line &line = m_lines[id];
                StopWaiting({Giver::Kind::Line, id});
                WakeWaiters(line, BeltLine::Never);
                line.belt.ForEachItem(
                    [&](int distance, ItemID item)
                    {
                        const int place = line.belt.Length() - EndMargin - distance;
                        const int tile = std::max(place, 0) / TileUnits;
                        m_looseItems[line.tiles[static_cast<std::size_t>(tile)]].push_back(
                            {place - tile * TileUnits, item});
                    });
                for (const PieceID tile : line.tiles)
                {
                    m_pieces[tile].part = Loose;
                    loose.push_back(tile);
                }
                line = {};
                m_linesAwake.Remove(id);
                m_freeLines.push_back(id);
            }
        }
    }

    void GridSim::PutTogether(std::vector<PieceID> &loose, std::vector<ItemStack> &left)
    {
        std::sort(loose.begin(), loose.end());
        std::vector<PieceID> tiles;
        for (const PieceID belt : loose)
        {
            if (m_pieces[belt].part != Loose)
            {
                continue;
            }
            PieceID start = belt;
            bool ring = false;
            for (PieceID before = PreviousInLine(start); before != NoPiece && !ring; before = PreviousInLine(start))
            {
                ring = before == belt;
                start = ring ? belt : before;
            }
            tiles.clear();
            for (PieceID tile = start; tile != NoPiece && (tiles.empty() || tile != start); tile = NextInLine(tile))
            {
                tiles.push_back(tile);
            }
            BuildLine(tiles, ring, left);
        }
    }

    void GridSim::BuildLine(const std::vector<PieceID> &tiles, bool ring, std::vector<ItemStack> &left)
    {
        const std::uint32_t id = TakeNumber(m_lines, m_freeLines);
        m_linesAwake.Resize(m_lines.size());
        Line &line = m_lines[id];
        const int length = static_cast<int>(tiles.size()) * TileUnits;
        line.belt = BeltLine(length, TypeOf(tiles.front()).beltSpeed, ring);
        line.tiles = tiles;

        // Front to back. An item too near the one in front of it, as after a turn, moves back.
        int nearest = 0;
        int first = -1;
        for (std::uint32_t place = static_cast<std::uint32_t>(tiles.size()); place-- > 0;)
        {
            Piece &piece = m_pieces[tiles[place]];
            piece.part = id;
            piece.place = place;
            auto &items = m_looseItems[tiles[place]];
            for (const LooseItem &item : items)
            {
                const int distance = std::max(DistanceOf(line, place, item.place), nearest);
                if (distance > length || (ring && first >= 0 && first + length - distance < ItemUnits))
                {
                    AddUp(left, item.item, 1);
                    continue;
                }
                line.belt.Append(distance, item.item);
                first = first < 0 ? distance : first;
                nearest = distance + ItemUnits;
            }
            items.clear();
        }
        m_linesAwake.Add(id);
    }
} // namespace imhotep::gridsim
