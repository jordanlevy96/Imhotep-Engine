/** @file GridSim.cpp Steps and queries of the grid simulation. Edits are in GridSimEdit.cpp. */
#include "gridsim/GridSim.h"

#include <algorithm>

namespace imhotep::gridsim
{
    GridSim::GridSim(std::shared_ptr<const Catalog> catalog, int width, int height)
        : m_catalog(std::move(catalog)), m_tiles(width, height), m_deposits(width, height), m_pieces(1), m_looseItems(1)
    {
    }

    // ------------------------------------------------------------------------
    // Steps
    // ------------------------------------------------------------------------

    void GridSim::Step()
    {
        ++m_step;
        m_minerAlarms.Ring(m_step,
                           [this](std::uint32_t id)
                           {
                               // An alarm can be left over from a miner that is gone.
                               if (id < m_miners.size() && m_miners[id].doneAt == m_step)
                               {
                                   m_minersAwake.Add(id);
                               }
                           });

        // All belts move before any item changes hands, so no belt sees another half-moved.
        m_linesAwake.ForEach([this](std::uint32_t id) { MoveLine(id); });
        m_linesAwake.ForEach([this](std::uint32_t id) { GiveFromLine(id); });
        m_minersAwake.ForEach([this](std::uint32_t id) { RunMiner(id); });
    }

    void GridSim::MoveLine(std::uint32_t id)
    {
        Line &line = m_lines[id];
        line.belt.Advance();
        if (line.belt.Travel() >= line.nextWake)
        {
            WakeWaiters(line, line.belt.Travel());
        }
    }

    void GridSim::GiveFromLine(std::uint32_t id)
    {
        Line &line = m_lines[id];
        if (line.belt.FrontAtEnd() && line.waiting.on == Waiting::On::Nothing)
        {
            const PieceID last = line.tiles.back();
            const Giver giver{true, id};
            if (GiveTo(giver, m_pieces[last].at + Offset(m_pieces[last].turn), line.belt.Front()))
            {
                line.belt.PopFront();
            }
        }
        if (!line.belt.CanMove())
        {
            m_linesAwake.Remove(id);
        }
    }

    void GridSim::RunMiner(std::uint32_t id)
    {
        m_minersAwake.Remove(id);
        Miner &miner = m_miners[id];
        const Piece &piece = m_pieces[miner.piece];
        const PieceType &type = m_catalog->Piece(piece.type);

        if (miner.doneAt != 0 && miner.doneAt <= m_step)
        {
            miner.doneAt = 0;
            TakeFromGround(id);
        }
        if (miner.held != None && miner.waiting.on == Waiting::On::Nothing &&
            GiveTo({false, id}, piece.at + TurnedTile(type, type.outlet, piece.turn), miner.held))
        {
            miner.held = None;
        }
        if (miner.held == None && miner.doneAt == 0)
        {
            if (HasGround(piece))
            {
                miner.doneAt = m_step + static_cast<std::uint64_t>(type.mineSteps);
                m_minerAlarms.Add(miner.doneAt, id);
            }
        }
    }

    bool GridSim::HasGround(const Piece &piece) const
    {
        const TilePos size = FootprintSize(m_catalog->Piece(piece.type), piece.turn);
        for (int i = 0; i < size.x * size.y; ++i)
        {
            if (m_deposits.Get(piece.at + TilePos{i % size.x, i / size.x}).amount != 0)
            {
                return true;
            }
        }
        return false;
    }

    void GridSim::TakeFromGround(std::uint32_t id)
    {
        Miner &miner = m_miners[id];
        const Piece &piece = m_pieces[miner.piece];
        const TilePos size = FootprintSize(m_catalog->Piece(piece.type), piece.turn);
        const int tiles = size.x * size.y;
        for (int tried = 0; tried < tiles; ++tried)
        {
            const int tile = static_cast<int>(miner.nextTile) % tiles;
            miner.nextTile = static_cast<std::uint32_t>((tile + 1) % tiles);
            const TilePos at = piece.at + TilePos{tile % size.x, tile / size.x};
            Deposit deposit = m_deposits.Get(at);
            if (deposit.amount == 0)
            {
                continue;
            }
            miner.held = deposit.item;
            if (deposit.amount != Deposit::Endless)
            {
                --deposit.amount;
                m_deposits.Set(at, deposit.amount == 0 ? Deposit{} : deposit);
            }
            return;
        }
    }

    bool GridSim::GiveTo(Giver giver, TilePos to, ItemID item)
    {
        const PieceID id = m_tiles.Get(to);
        if (id != NoPiece)
        {
            switch (TypeOf(id).kind)
            {
            case PieceKind::Belt:
                return GiveToBelt(giver, id, item);
            case PieceKind::Chest:
                return GiveToChest(giver, id, item);
            case PieceKind::Miner:
                break;
            }
        }
        Wait(giver, {Waiting::On::Edit, 0, 0});
        return false;
    }

    bool GridSim::GiveToBelt(Giver giver, PieceID belt, ItemID item)
    {
        const std::uint32_t lineID = m_pieces[belt].part;
        Line &line = m_lines[lineID];
        int distance = DistanceOf(line, m_pieces[belt].place, TileUnits / 2);
        if (giver.isLine)
        {
            const PieceID from = m_lines[giver.id].tiles.back();
            if (m_pieces[belt].turn == Opposite(m_pieces[from].turn))
            {
                Wait(giver, {Waiting::On::Edit, 0, 0}); // Two belts that face each other
                return false;
            }
            if (EntersAtStart(from, belt))
            {
                distance = line.belt.Length();
            }
        }

        const BeltLine::Room room = line.belt.FindRoom(distance);
        if (!room.fits)
        {
            const std::uint64_t travel =
                room.wait == BeltLine::Never ? BeltLine::Never : line.belt.Travel() + room.wait;
            Wait(giver, {Waiting::On::Line, lineID, travel});
            return false;
        }
        if (giver.isLine)
        {
            // Two belts that join at the same tile take turns.
            Line &from = m_lines[giver.id];
            const bool otherReady = OtherLineReady(giver.id, belt);
            if (from.giveWay && otherReady)
            {
                from.giveWay = false;
                Wait(giver, {Waiting::On::Line, lineID, line.belt.Travel()});
                return false;
            }
            from.giveWay = true;
        }
        line.belt.Insert(room, distance, item);
        m_linesAwake.Add(lineID);
        return true;
    }

    /// The belt on the other side of the tile `belt` is about to give it an item in this same step.
    bool GridSim::OtherLineReady(std::uint32_t line, PieceID belt) const
    {
        const PieceID from = m_lines[line].tiles.back();
        const PieceID other = m_tiles.Get(m_pieces[belt].at + Offset(m_pieces[from].turn));
        if (!IsBelt(other) || m_pieces[other].turn != Opposite(m_pieces[from].turn))
        {
            return false;
        }
        const Line &otherLine = m_lines[m_pieces[other].part];
        return otherLine.belt.FrontAtEnd() && otherLine.waiting.on == Waiting::On::Nothing;
    }

    bool GridSim::GiveToChest(Giver giver, PieceID chestPiece, ItemID item)
    {
        const std::uint32_t id = m_pieces[chestPiece].part;
        Chest &chest = m_chests[id];
        if (chest.total >= static_cast<std::uint32_t>(TypeOf(chestPiece).capacity))
        {
            Wait(giver, {Waiting::On::Chest, id, 0});
            return false;
        }
        AddUp(chest.contents, item, 1);
        ++chest.total;
        return true;
    }

    // ------------------------------------------------------------------------
    // Waiting and waking
    // ------------------------------------------------------------------------

    GridSim::Waiting &GridSim::WaitingOf(Giver giver)
    {
        return giver.isLine ? m_lines[giver.id].waiting : m_miners[giver.id].waiting;
    }

    void GridSim::Wait(Giver giver, Waiting waiting)
    {
        WaitingOf(giver) = waiting;
        if (waiting.on == Waiting::On::Line)
        {
            Line &line = m_lines[waiting.id];
            line.waiters.push_back({giver, waiting.travel});
            line.nextWake = std::min(line.nextWake, waiting.travel);
        }
        else if (waiting.on == Waiting::On::Chest)
        {
            m_chests[waiting.id].waiters.push_back(giver);
        }
    }

    void GridSim::StopWaiting(Giver giver)
    {
        Waiting &waiting = WaitingOf(giver);
        if (waiting.on == Waiting::On::Line)
        {
            Line &line = m_lines[waiting.id];
            line.waiters.erase(std::remove_if(line.waiters.begin(), line.waiters.end(),
                                              [giver](const Waiter &waiter) { return waiter.giver == giver; }),
                               line.waiters.end());
            line.nextWake = BeltLine::Never;
            for (const Waiter &waiter : line.waiters)
            {
                line.nextWake = std::min(line.nextWake, waiter.travel);
            }
        }
        else if (waiting.on == Waiting::On::Chest)
        {
            auto &waiters = m_chests[waiting.id].waiters;
            waiters.erase(std::remove(waiters.begin(), waiters.end(), giver), waiters.end());
        }
        waiting = {};
    }

    void GridSim::Wake(Giver giver)
    {
        (giver.isLine ? m_linesAwake : m_minersAwake).Add(giver.id);
    }

    void GridSim::WakeWaiters(Line &line, std::uint64_t travel)
    {
        line.nextWake = BeltLine::Never;
        std::size_t kept = 0;
        for (const Waiter &waiter : line.waiters)
        {
            if (waiter.travel <= travel)
            {
                WaitingOf(waiter.giver) = {};
                Wake(waiter.giver);
                continue;
            }
            line.nextWake = std::min(line.nextWake, waiter.travel);
            line.waiters[kept++] = waiter;
        }
        line.waiters.resize(kept);
    }

    void GridSim::WakeWaiters(Chest &chest)
    {
        for (const Giver giver : chest.waiters)
        {
            WaitingOf(giver) = {};
            Wake(giver);
        }
        chest.waiters.clear();
    }

    void GridSim::WakeAll()
    {
        for (std::uint32_t id = 0; id < m_lines.size(); ++id)
        {
            if (!m_lines[id].tiles.empty())
            {
                StopWaiting({true, id});
                Wake({true, id});
            }
        }
        for (std::uint32_t id = 0; id < m_miners.size(); ++id)
        {
            if (m_miners[id].piece != NoPiece)
            {
                StopWaiting({false, id});
                Wake({false, id});
            }
        }
    }

    // ------------------------------------------------------------------------
    // Chests and queries
    // ------------------------------------------------------------------------

    std::uint32_t GridSim::PutIn(TilePos at, ItemID item, std::uint32_t count)
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || TypeOf(id).kind != PieceKind::Chest || !m_catalog->HasItem(item))
        {
            return 0;
        }
        Chest &chest = m_chests[m_pieces[id].part];
        // It can hold more than its capacity, if that was larger when the grid was saved.
        const auto capacity = static_cast<std::uint32_t>(TypeOf(id).capacity);
        const std::uint32_t added = std::min(count, capacity - std::min(capacity, chest.total));
        if (added != 0)
        {
            AddUp(chest.contents, item, added);
            chest.total += added;
        }
        return added;
    }

    std::uint32_t GridSim::TakeOut(TilePos at, ItemID item, std::uint32_t count)
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || TypeOf(id).kind != PieceKind::Chest)
        {
            return 0;
        }
        Chest &chest = m_chests[m_pieces[id].part];
        const auto stack = std::find_if(chest.contents.begin(), chest.contents.end(),
                                        [item](const ItemStack &held) { return held.item == item; });
        if (stack == chest.contents.end() || count == 0)
        {
            return 0;
        }
        const std::uint32_t taken = std::min(count, stack->count);
        stack->count -= taken;
        chest.total -= taken;
        if (stack->count == 0)
        {
            chest.contents.erase(stack);
        }
        WakeWaiters(chest);
        return taken;
    }

    std::vector<ItemStack> GridSim::Contents(TilePos at) const
    {
        const PieceID id = m_tiles.Get(at);
        return id != NoPiece && TypeOf(id).kind == PieceKind::Chest ? m_chests[m_pieces[id].part].contents
                                                                    : std::vector<ItemStack>{};
    }

    MinerState GridSim::StateOfMiner(TilePos at) const
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || TypeOf(id).kind != PieceKind::Miner)
        {
            return MinerState::Empty;
        }
        const Miner &miner = m_miners[m_pieces[id].part];
        if (miner.held != None)
        {
            return MinerState::Blocked;
        }
        return miner.doneAt != 0 || HasGround(m_pieces[id]) ? MinerState::Mining : MinerState::Empty;
    }

    float GridSim::MinerProgress(TilePos at) const
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || TypeOf(id).kind != PieceKind::Miner)
        {
            return 0.0f;
        }
        const Miner &miner = m_miners[m_pieces[id].part];
        if (miner.doneAt == 0)
        {
            return miner.held != None ? 1.0f : 0.0f;
        }
        const float left = static_cast<float>(miner.doneAt - m_step) / static_cast<float>(TypeOf(id).mineSteps);
        return 1.0f - std::min(left, 1.0f);
    }

    void GridSim::ItemsIn(TilePos northWest, TilePos southEast, std::vector<BeltItem> &items) const
    {
        std::vector<std::uint32_t> lines;
        for (int y = std::max(northWest.y, 0); y <= std::min(southEast.y, Height() - 1); ++y)
        {
            for (int x = std::max(northWest.x, 0); x <= std::min(southEast.x, Width() - 1); ++x)
            {
                const PieceID id = m_tiles.Get({x, y});
                if (IsBelt(id) && !m_lines[m_pieces[id].part].belt.Empty())
                {
                    lines.push_back(m_pieces[id].part);
                }
            }
        }
        std::sort(lines.begin(), lines.end());
        lines.erase(std::unique(lines.begin(), lines.end()), lines.end());

        for (const std::uint32_t id : lines)
        {
            const Line &line = m_lines[id];
            const int tiles = static_cast<int>(line.tiles.size());
            line.belt.ForEachItem(
                [&](int distance, ItemID item)
                {
                    const int place = line.belt.Length() - distance - EndMargin;
                    const int tile = std::max(place, 0) / TileUnits;
                    const Piece &belt = m_pieces[line.tiles[static_cast<std::size_t>(tile)]];
                    if (belt.at.x < northWest.x || belt.at.x > southEast.x || belt.at.y < northWest.y ||
                        belt.at.y > southEast.y)
                    {
                        return;
                    }
                    // Straight to the middle of the tile, then straight out: a curve is two half tiles.
                    const float past = static_cast<float>(place - tile * TileUnits) / TileUnits - 0.5f;
                    Direction way = belt.turn;
                    if (past < 0.0f && (tile > 0 || line.belt.IsRing()))
                    {
                        way = m_pieces[line.tiles[static_cast<std::size_t>((tile + tiles - 1) % tiles)]].turn;
                    }
                    const TilePos along = Offset(way);
                    items.push_back({static_cast<float>(belt.at.x) + 0.5f + past * static_cast<float>(along.x),
                                     static_cast<float>(belt.at.y) + 0.5f + past * static_cast<float>(along.y), item});
                });
        }
    }

    GridSim::Counts GridSim::Count() const
    {
        Counts counts;
        for (const Line &line : m_lines)
        {
            counts.belts += line.tiles.size();
            counts.lines += line.tiles.empty() ? 0 : 1;
            counts.itemsOnBelts += line.belt.Count();
        }
        counts.linesAwake = m_linesAwake.Count();
        counts.miners = m_miners.size() - m_freeMiners.size();
        counts.minersAwake = m_minersAwake.Count();
        counts.chests = m_chests.size() - m_freeChests.size();
        return counts;
    }

    int GridSim::DistanceOf(const Line &line, std::uint32_t place, int along)
    {
        return line.belt.Length() - EndMargin - static_cast<int>(place) * TileUnits - along;
    }

    void GridSim::AddUp(std::vector<ItemStack> &stacks, ItemID item, std::uint32_t count)
    {
        for (ItemStack &stack : stacks)
        {
            if (stack.item == item)
            {
                stack.count += count;
                return;
            }
        }
        stacks.push_back({item, count});
    }

    std::string GridSim::FindMistake() const
    {
        const auto isListed = [this](Giver giver, const Waiting &waiting)
        {
            switch (waiting.on)
            {
            case Waiting::On::Line:
            {
                const auto &waiters = m_lines[waiting.id].waiters;
                return std::count_if(waiters.begin(), waiters.end(), [&](const Waiter &waiter)
                                     { return waiter.giver == giver && waiter.travel == waiting.travel; }) == 1;
            }
            case Waiting::On::Chest:
            {
                const auto &waiters = m_chests[waiting.id].waiters;
                return std::count(waiters.begin(), waiters.end(), giver) == 1;
            }
            default:
                return true;
            }
        };

        for (std::uint32_t id = 0; id < m_lines.size(); ++id)
        {
            const Line &line = m_lines[id];
            const std::string name = "line " + std::to_string(id) + ": ";
            if (const std::string mistake = line.belt.FindMistake(); !mistake.empty())
            {
                return name + mistake;
            }
            for (std::uint32_t place = 0; place < line.tiles.size(); ++place)
            {
                const Piece &piece = m_pieces[line.tiles[place]];
                if (piece.part != id || piece.place != place || m_tiles.Get(piece.at) != line.tiles[place])
                {
                    return name + "a tile doesn't know its place";
                }
                const PieceID next = NextInLine(line.tiles[place]);
                const bool last = place + 1 == line.tiles.size();
                if (last ? (line.belt.IsRing() ? next != line.tiles.front() : next != NoPiece)
                         : next != line.tiles[place + 1])
                {
                    return name + "it isn't the line the belts make";
                }
            }
            if (line.tiles.empty()
                    ? m_linesAwake.Has(id) || !line.waiters.empty() || !line.belt.Empty()
                    : !m_linesAwake.Has(id) &&
                          (line.belt.CanMove() || (line.belt.FrontAtEnd() && line.waiting.on == Waiting::On::Nothing)))
            {
                return name + "awake when it shouldn't be, or asleep with something to do";
            }
            if (!isListed({true, id}, line.waiting) ||
                (line.waiting.on != Waiting::On::Nothing && !line.belt.FrontAtEnd()))
            {
                return name + "it waits for something that won't wake it";
            }
        }
        for (std::uint32_t id = 0; id < m_miners.size(); ++id)
        {
            const Miner &miner = m_miners[id];
            const std::string name = "miner " + std::to_string(id) + ": ";
            if (!isListed({false, id}, miner.waiting) ||
                (miner.waiting.on != Waiting::On::Nothing && miner.held == None))
            {
                return name + "it waits for something that won't wake it";
            }
            if (miner.piece != NoPiece && !m_minersAwake.Has(id) && miner.doneAt <= m_step &&
                miner.waiting.on == Waiting::On::Nothing && (miner.held != None || HasGround(m_pieces[miner.piece])))
            {
                return name + "asleep with something to do";
            }
        }
        for (std::uint32_t id = 0; id < m_chests.size(); ++id)
        {
            const Chest &chest = m_chests[id];
            std::uint32_t total = 0;
            for (const ItemStack &stack : chest.contents)
            {
                total += stack.count;
            }
            if (total != chest.total)
            {
                return "chest " + std::to_string(id) + ": its count is wrong";
            }
        }
        return {};
    }
} // namespace imhotep::gridsim
