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
        const auto ring = [this](AlarmClock &alarms, const auto &workers, AwakeSet &awake)
        {
            alarms.Ring(m_step,
                        [&](std::uint32_t id)
                        {
                            // An alarm can be left over from one that is gone or was stopped.
                            if (id < workers.size() && workers[id].doneAt == m_step)
                            {
                                awake.Add(id);
                            }
                        });
        };
        ring(m_minerAlarms, m_miners, m_minersAwake);
        ring(m_makerAlarms, m_makers, m_makersAwake);
        ring(m_armAlarms, m_arms, m_armsAwake);

        // All belts move before any item changes hands, so no belt sees another half-moved.
        m_linesAwake.ForEach([this](std::uint32_t id) { MoveLine(id); });
        m_linesAwake.ForEach([this](std::uint32_t id) { GiveFromLine(id); });
        m_minersAwake.ForEach([this](std::uint32_t id) { RunMiner(id); });
        m_makersAwake.ForEach([this](std::uint32_t id) { RunMaker(id); });
        m_armsAwake.ForEach([this](std::uint32_t id) { RunArm(id); });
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
            const Giver giver{Giver::Kind::Line, id};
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
            GiveTo({Giver::Kind::Miner, id}, piece.at + TurnedTile(type, type.outlet, piece.turn), miner.held))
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
            case PieceKind::Maker:
                return GiveToMaker(giver, id, item);
            case PieceKind::Miner:
            case PieceKind::Arm:
                break;
            }
        }
        Wait(giver, {Waiting::On::Neighbors});
        return false;
    }

    bool GridSim::GiveToBelt(Giver giver, PieceID belt, ItemID item)
    {
        const std::uint32_t lineID = m_pieces[belt].part;
        Line &line = m_lines[lineID];
        int distance = DistanceOf(line, m_pieces[belt].place, TileUnits / 2);
        if (giver.kind == Giver::Kind::Line)
        {
            const PieceID from = m_lines[giver.id].tiles.back();
            if (m_pieces[belt].turn == Opposite(m_pieces[from].turn))
            {
                Wait(giver, {Waiting::On::Neighbors}); // Two belts that face each other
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
            Wait(giver, {Waiting::On::Line, lineID, travel, false, distance, distance});
            return false;
        }
        if (giver.kind == Giver::Kind::Line)
        {
            // Two belts that join at the same tile take turns.
            Line &from = m_lines[giver.id];
            const bool otherReady = OtherLineReady(giver.id, belt);
            if (from.giveWay && otherReady)
            {
                from.giveWay = false;
                Wait(giver, {Waiting::On::Line, lineID, line.belt.Travel(), false, distance, distance});
                return false;
            }
            from.giveWay = true;
        }
        line.belt.Insert(room, distance, item);
        m_linesAwake.Add(lineID);
        WakeFor(line, true, {distance, distance});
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
            Wait(giver, {Waiting::On::Chest, id});
            return false;
        }
        AddUp(chest.contents, item, 1);
        ++chest.total;
        WakeArmsAround(chestPiece);
        return true;
    }

    // ------------------------------------------------------------------------
    // Makers
    // ------------------------------------------------------------------------

    void GridSim::RunMaker(std::uint32_t id)
    {
        Maker &maker = m_makers[id];
        if (maker.doneAt != 0 && maker.doneAt <= m_step)
        {
            maker.doneAt = 0;
            for (const ItemStack &used : RecipeOf(maker)->takes)
            {
                TakeAway(maker.in, used.item, used.count);
            }
            for (const ItemStack &made : RecipeOf(maker)->gives)
            {
                AddUp(maker.out, made.item, made.count);
            }
            Changed(id);
        }
        if (maker.doneAt == 0 && HasAll(maker) && !IsFull(maker))
        {
            maker.doneAt = m_step + static_cast<std::uint64_t>(RecipeOf(maker)->steps);
            m_makerAlarms.Add(maker.doneAt, id);
        }
        m_makersAwake.Remove(id);
    }

    const Recipe *GridSim::RecipeOf(const Maker &maker) const
    {
        return maker.recipe == None ? nullptr : &m_catalog->GetRecipe(maker.recipe);
    }

    std::uint32_t GridSim::RoomIn(const Maker &maker, ItemID item) const
    {
        const Recipe *recipe = RecipeOf(maker);
        const std::uint32_t most =
            recipe ? CountOf(recipe->takes, item) * static_cast<std::uint32_t>(HoldsOf(maker)) : 0;
        // It can hold more than that, if a run took more when the grid was saved.
        return most - std::min(most, CountOf(maker.in, item));
    }

    bool GridSim::HasAll(const Maker &maker) const
    {
        const Recipe *recipe = RecipeOf(maker);
        return recipe && std::all_of(recipe->takes.begin(), recipe->takes.end(), [&maker](const ItemStack &needed)
                                     { return CountOf(maker.in, needed.item) >= needed.count; });
    }

    bool GridSim::IsFull(const Maker &maker) const
    {
        const Recipe *recipe = RecipeOf(maker);
        const auto runs = static_cast<std::uint32_t>(HoldsOf(maker) - 1);
        return recipe && std::any_of(recipe->gives.begin(), recipe->gives.end(), [&](const ItemStack &made)
                                     { return CountOf(maker.out, made.item) > made.count * runs; });
    }

    void GridSim::Changed(std::uint32_t id)
    {
        Maker &maker = m_makers[id];
        if (!HasAll(maker))
        {
            maker.doneAt = 0;
        }
        m_makersAwake.Add(id);
        WakeWaiters(maker.waiters);
        WakeArmsAround(maker.piece);
    }

    void GridSim::UseRecipe(Maker &maker, RecipeID recipe)
    {
        maker.recipe = recipe;
        std::vector<ItemStack> held = std::move(maker.in);
        maker.in.clear();
        for (const ItemStack &stack : held)
        {
            // Empty now, so there is room for each item that the recipe takes.
            AddUp(RoomIn(maker, stack.item) != 0 ? maker.in : maker.out, stack.item, stack.count);
        }
        if (!HasAll(maker))
        {
            maker.doneAt = 0;
        }
    }

    bool GridSim::GiveToMaker(Giver giver, PieceID makerPiece, ItemID item)
    {
        const std::uint32_t id = m_pieces[makerPiece].part;
        Maker &maker = m_makers[id];
        if (RoomIn(maker, item) == 0)
        {
            Wait(giver, {Waiting::On::Maker, id});
            return false;
        }
        AddUp(maker.in, item, 1);
        m_makersAwake.Add(id);
        return true;
    }

    // ------------------------------------------------------------------------
    // Arms
    // ------------------------------------------------------------------------

    void GridSim::RunArm(std::uint32_t id)
    {
        m_armsAwake.Remove(id);
        Arm &arm = m_arms[id];
        if (arm.doneAt > m_step || arm.waiting.on != Waiting::On::Nothing)
        {
            return;
        }
        arm.doneAt = 0;
        const Piece &piece = m_pieces[arm.piece];
        const int steps = TypeOf(arm.piece).armSteps;
        const Giver self{Giver::Kind::Arm, id};
        int way = 0;
        if (arm.held != None)
        {
            if (!GiveTo(self, piece.at + Offset(piece.turn), arm.held))
            {
                return;
            }
            arm.held = None;
            way = steps - steps / 2;
        }
        else
        {
            const Takable what = FindTakable(arm);
            if (what.item == None)
            {
                Wait(self, what.waiting);
                return;
            }
            TakeFrom(piece.at + Offset(Opposite(piece.turn)), what);
            arm.held = what.item;
            way = steps / 2;
        }
        arm.doneAt = m_step + static_cast<std::uint64_t>(way);
        m_armAlarms.Add(arm.doneAt, id);
    }

    /// Would it take the item, now or later? A maker only what it needs right now, so that no arm stands there
    /// with an item that it can't put down while others are missing.
    bool GridSim::Wants(PieceID target, ItemID item) const
    {
        return TypeOf(target).kind != PieceKind::Maker || RoomIn(m_makers[m_pieces[target].part], item) != 0;
    }

    GridSim::Takable GridSim::FindTakable(const Arm &arm) const
    {
        const Piece &piece = m_pieces[arm.piece];
        const PieceID source = m_tiles.Get(piece.at + Offset(Opposite(piece.turn)));
        const PieceID target = m_tiles.Get(piece.at + Offset(piece.turn));
        const Takable nothing{None, {}, {Waiting::On::Neighbors}};
        if (source == NoPiece || target == NoPiece || TypeOf(target).kind == PieceKind::Miner ||
            TypeOf(target).kind == PieceKind::Arm)
        {
            return nothing;
        }
        const auto firstOf = [&](const std::vector<ItemStack> &stacks)
        {
            const auto stack = std::find_if(stacks.begin(), stacks.end(),
                                            [&](const ItemStack &held) { return Wants(target, held.item); });
            return stack == stacks.end() ? nothing : Takable{stack->item};
        };
        switch (TypeOf(source).kind)
        {
        case PieceKind::Belt:
            return FindOnBelt(source, target);
        case PieceKind::Chest:
            return firstOf(m_chests[m_pieces[source].part].contents);
        case PieceKind::Maker:
            return firstOf(m_makers[m_pieces[source].part].out);
        default:
            return nothing;
        }
    }

    /// The first item on the belt's tile that the target wants. If none, waits for the next to get there.
    GridSim::Takable GridSim::FindOnBelt(PieceID belt, PieceID target) const
    {
        const std::uint32_t id = m_pieces[belt].part;
        const Line &line = m_lines[id];
        const auto wanted = [&](ItemID item)
        {
            return Wants(target, item);
        };
        const auto [near, far] = PartOn(m_pieces[belt]);
        const BeltLine::Found next = line.belt.FindItem(near - 1, wanted);
        if (next.found && next.distance <= far)
        {
            return {line.belt.ItemAt(next.index), next, {}};
        }
        std::uint64_t travel = BeltLine::Never;
        if (next.found)
        {
            travel = line.belt.Travel() + static_cast<std::uint64_t>(next.distance - far);
        }
        else if (line.belt.IsRing())
        {
            // One that is past comes round again.
            if (const BeltLine::Found again = line.belt.FindItem(-1, wanted); again.found)
            {
                travel = line.belt.Travel() + static_cast<std::uint64_t>(again.distance + line.belt.Length() - far);
            }
        }
        return {None, {}, {Waiting::On::Line, id, travel, true, near, far}};
    }

    void GridSim::TakeFrom(TilePos from, const Takable &what)
    {
        const PieceID source = m_tiles.Get(from);
        if (!IsBelt(source))
        {
            TakeOut(from, what.item, 1);
            return;
        }
        const std::uint32_t id = m_pieces[source].part;
        Line &line = m_lines[id];
        const BeltLine::Stretch room = line.belt.Take(what.onBelt);
        if (what.onBelt.index == 0)
        {
            StopWaiting({Giver::Kind::Line, id}); // It waited to hand on this item.
        }
        WakeFor(line, false, room);
        m_linesAwake.Add(id);
    }

    // ------------------------------------------------------------------------
    // Waiting and waking
    // ------------------------------------------------------------------------

    GridSim::Waiting &GridSim::WaitingOf(Giver giver)
    {
        switch (giver.kind)
        {
        case Giver::Kind::Line:
            return m_lines[giver.id].waiting;
        case Giver::Kind::Miner:
            return m_miners[giver.id].waiting;
        default:
            return m_arms[giver.id].waiting;
        }
    }

    void GridSim::Wait(Giver giver, Waiting waiting)
    {
        WaitingOf(giver) = waiting;
        if (waiting.on == Waiting::On::Line)
        {
            Line &line = m_lines[waiting.id];
            line.waiters.push_back({giver, waiting});
            line.nextWake = std::min(line.nextWake, waiting.travel);
        }
        else if (waiting.on == Waiting::On::Chest)
        {
            m_chests[waiting.id].waiters.push_back(giver);
        }
        else if (waiting.on == Waiting::On::Maker)
        {
            m_makers[waiting.id].waiters.push_back(giver);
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
                line.nextWake = std::min(line.nextWake, waiter.waiting.travel);
            }
        }
        else if (waiting.on == Waiting::On::Chest || waiting.on == Waiting::On::Maker)
        {
            auto &waiters =
                waiting.on == Waiting::On::Chest ? m_chests[waiting.id].waiters : m_makers[waiting.id].waiters;
            waiters.erase(std::remove(waiters.begin(), waiters.end(), giver), waiters.end());
        }
        waiting = {};
    }

    void GridSim::Wake(Giver giver)
    {
        switch (giver.kind)
        {
        case Giver::Kind::Line:
            return m_linesAwake.Add(giver.id);
        case Giver::Kind::Miner:
            return m_minersAwake.Add(giver.id);
        case Giver::Kind::Arm:
            return m_armsAwake.Add(giver.id);
        }
    }

    void GridSim::WakeWaiters(Line &line, std::uint64_t travel)
    {
        line.nextWake = BeltLine::Never;
        std::size_t kept = 0;
        for (const Waiter &waiter : line.waiters)
        {
            if (waiter.waiting.travel <= travel)
            {
                WaitingOf(waiter.giver) = {};
                Wake(waiter.giver);
                continue;
            }
            line.nextWake = std::min(line.nextWake, waiter.waiting.travel);
            line.waiters[kept++] = waiter;
        }
        line.waiters.resize(kept);
    }

    void GridSim::WakeWaiters(std::vector<Giver> &waiters)
    {
        for (const Giver giver : waiters)
        {
            WaitingOf(giver) = {};
            Wake(giver);
        }
        waiters.clear();
    }

    void GridSim::WakeFor(Line &line, bool item, BeltLine::Stretch at)
    {
        bool isThere = false;
        for (Waiter &waiter : line.waiters)
        {
            Waiting &waiting = waiter.waiting;
            int nearest = at.near;
            if (waiting.forItem != item || (at.far < waiting.near && !line.belt.IsRing()))
            {
                continue; // It is past them already.
            }
            nearest += at.far < waiting.near ? line.belt.Length() : 0;
            const std::uint64_t travel =
                line.belt.Travel() + static_cast<std::uint64_t>(std::max(nearest - waiting.far, 0));
            if (travel < waiting.travel)
            {
                waiting.travel = travel;
                WaitingOf(waiter.giver).travel = travel;
                line.nextWake = std::min(line.nextWake, travel);
            }
            isThere = isThere || waiting.travel <= line.belt.Travel();
        }
        if (isThere)
        {
            WakeWaiters(line, line.belt.Travel());
        }
    }

    void GridSim::WakeArmsAround(PieceID id)
    {
        const Piece &piece = m_pieces[id];
        ForEachAround(piece.at, FootprintSize(TypeOf(id), piece.turn),
                      [this](PieceID beside)
                      {
                          if (TypeOf(beside).kind != PieceKind::Arm)
                          {
                              return;
                          }
                          const Giver arm{Giver::Kind::Arm, m_pieces[beside].part};
                          if (m_arms[arm.id].held == None && WaitingOf(arm).on != Waiting::On::Nothing)
                          {
                              StopWaiting(arm);
                              Wake(arm);
                          }
                      });
    }

    void GridSim::WakeAll()
    {
        const auto wake = [this](Giver giver)
        {
            StopWaiting(giver);
            Wake(giver);
        };
        for (std::uint32_t id = 0; id < m_lines.size(); ++id)
        {
            if (!m_lines[id].tiles.empty())
            {
                wake({Giver::Kind::Line, id});
            }
        }
        for (std::uint32_t id = 0; id < m_miners.size(); ++id)
        {
            if (m_miners[id].piece != NoPiece)
            {
                wake({Giver::Kind::Miner, id});
            }
        }
        for (std::uint32_t id = 0; id < m_makers.size(); ++id)
        {
            if (m_makers[id].piece != NoPiece)
            {
                m_makersAwake.Add(id);
            }
        }
        for (std::uint32_t id = 0; id < m_arms.size(); ++id)
        {
            if (m_arms[id].piece != NoPiece)
            {
                wake({Giver::Kind::Arm, id});
            }
        }
    }

    // ------------------------------------------------------------------------
    // What is inside, and other queries
    // ------------------------------------------------------------------------

    std::uint32_t GridSim::PutIn(TilePos at, ItemID item, std::uint32_t count)
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || !m_catalog->HasItem(item))
        {
            return 0;
        }
        const std::uint32_t part = m_pieces[id].part;
        const std::uint32_t added = std::min(count, RoomFor(at, item));
        if (TypeOf(id).kind == PieceKind::Chest)
        {
            m_chests[part].total += added;
            AddUp(m_chests[part].contents, item, added);
        }
        else if (TypeOf(id).kind == PieceKind::Maker)
        {
            AddUp(m_makers[part].in, item, added);
            m_makersAwake.Add(part);
        }
        if (added != 0)
        {
            WakeArmsAround(id);
        }
        return added;
    }

    std::uint32_t GridSim::RoomFor(TilePos at, ItemID item) const
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || !m_catalog->HasItem(item))
        {
            return 0;
        }
        const std::uint32_t part = m_pieces[id].part;
        switch (TypeOf(id).kind)
        {
        case PieceKind::Chest:
        {
            // It can hold more than its capacity, if that was larger when the grid was saved.
            const auto capacity = static_cast<std::uint32_t>(TypeOf(id).capacity);
            return capacity - std::min(capacity, m_chests[part].total);
        }
        case PieceKind::Maker:
            return RoomIn(m_makers[part], item);
        default:
            return 0;
        }
    }

    std::uint32_t GridSim::Offers(TilePos at, ItemID item) const
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece)
        {
            return 0;
        }
        const std::uint32_t part = m_pieces[id].part;
        switch (TypeOf(id).kind)
        {
        case PieceKind::Chest:
            return CountOf(m_chests[part].contents, item);
        case PieceKind::Maker:
            return CountOf(m_makers[part].out, item);
        default:
            return 0;
        }
    }

    std::uint32_t GridSim::TakeOut(TilePos at, ItemID item, std::uint32_t count)
    {
        const PieceID id = m_tiles.Get(at);
        std::uint32_t taken = 0;
        if (id != NoPiece && TypeOf(id).kind == PieceKind::Chest)
        {
            Chest &chest = m_chests[m_pieces[id].part];
            taken = TakeAway(chest.contents, item, count);
            chest.total -= taken;
            if (taken != 0)
            {
                WakeWaiters(chest.waiters);
            }
        }
        else if (id != NoPiece && TypeOf(id).kind == PieceKind::Maker)
        {
            Maker &maker = m_makers[m_pieces[id].part];
            taken = TakeAway(maker.out, item, count);
            taken += TakeAway(maker.in, item, count - taken);
            if (taken != 0)
            {
                Changed(m_pieces[id].part);
            }
        }
        return taken;
    }

    std::vector<ItemStack> GridSim::Contents(TilePos at) const
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece)
        {
            return {};
        }
        const std::uint32_t part = m_pieces[id].part;
        switch (TypeOf(id).kind)
        {
        case PieceKind::Chest:
            return m_chests[part].contents;
        case PieceKind::Maker:
        {
            std::vector<ItemStack> all = m_makers[part].in;
            for (const ItemStack &stack : m_makers[part].out)
            {
                AddUp(all, stack.item, stack.count);
            }
            return all;
        }
        case PieceKind::Arm:
            return m_arms[part].held == None ? std::vector<ItemStack>{}
                                             : std::vector<ItemStack>{{m_arms[part].held, 1}};
        default:
            return {};
        }
    }

    MakerInfo GridSim::MakerAt(TilePos at) const
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || TypeOf(id).kind != PieceKind::Maker || m_makers[m_pieces[id].part].recipe == None)
        {
            return {};
        }
        const Maker &maker = m_makers[m_pieces[id].part];
        if (maker.doneAt != 0)
        {
            return {maker.recipe, MakerState::Making, Progress(maker.doneAt, RecipeOf(maker)->steps)};
        }
        return {maker.recipe, IsFull(maker) ? MakerState::Full : MakerState::Waiting, 0.0f};
    }

    ArmInfo GridSim::ArmAt(TilePos at) const
    {
        const PieceID id = m_tiles.Get(at);
        if (id == NoPiece || TypeOf(id).kind != PieceKind::Arm)
        {
            return {};
        }
        const Arm &arm = m_arms[m_pieces[id].part];
        const int steps = TypeOf(id).armSteps;
        if (arm.held != None)
        {
            return arm.doneAt == 0 ? ArmInfo{ArmState::Blocked, arm.held, 1.0f}
                                   : ArmInfo{ArmState::Bringing, arm.held, Progress(arm.doneAt, steps / 2)};
        }
        return arm.doneAt == 0 ? ArmInfo{ArmState::Waiting, None, 0.0f}
                               : ArmInfo{ArmState::Returning, None, 1.0f - Progress(arm.doneAt, steps - steps / 2)};
    }

    /// How far something that takes this many steps is, from 0 to 1.
    float GridSim::Progress(std::uint64_t doneAt, int steps) const
    {
        const float left = static_cast<float>(doneAt - m_step) / static_cast<float>(steps);
        return 1.0f - std::min(left, 1.0f);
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
        return Progress(miner.doneAt, TypeOf(id).mineSteps);
    }

    bool GridSim::IsBeltRunning(TilePos at) const
    {
        const PieceID id = m_tiles.Get(at);
        return IsBelt(id) && !m_lines[m_pieces[id].part].belt.StandsStill(PartOn(m_pieces[id]));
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
        counts.makers = m_makers.size() - m_freeMakers.size();
        counts.makersAwake = m_makersAwake.Count();
        counts.arms = m_arms.size() - m_freeArms.size();
        counts.armsAwake = m_armsAwake.Count();
        return counts;
    }

    int GridSim::DistanceOf(const Line &line, std::uint32_t place, int along)
    {
        return line.belt.Length() - EndMargin - static_cast<int>(place) * TileUnits - along;
    }

    BeltLine::Stretch GridSim::PartOn(const Piece &belt) const
    {
        const Line &line = m_lines[belt.part];
        // Half an item more at the start of a line
        const int far = belt.place == 0 ? line.belt.Length() : DistanceOf(line, belt.place, 0);
        return {DistanceOf(line, belt.place, TileUnits) + 1, far};
    }

    void GridSim::AddUp(std::vector<ItemStack> &stacks, ItemID item, std::uint32_t count)
    {
        if (count == 0)
        {
            return;
        }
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

    std::uint32_t GridSim::CountOf(const std::vector<ItemStack> &stacks, ItemID item)
    {
        const auto stack =
            std::find_if(stacks.begin(), stacks.end(), [item](const ItemStack &held) { return held.item == item; });
        return stack == stacks.end() ? 0 : stack->count;
    }

    std::uint32_t GridSim::TakeAway(std::vector<ItemStack> &stacks, ItemID item, std::uint32_t count)
    {
        const auto stack =
            std::find_if(stacks.begin(), stacks.end(), [item](const ItemStack &held) { return held.item == item; });
        if (stack == stacks.end())
        {
            return 0;
        }
        const std::uint32_t taken = std::min(count, stack->count);
        stack->count -= taken;
        if (stack->count == 0)
        {
            stacks.erase(stack);
        }
        return taken;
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
                                     { return waiter.giver == giver && waiter.waiting.travel == waiting.travel; }) == 1;
            }
            case Waiting::On::Chest:
            case Waiting::On::Maker:
            {
                const auto &waiters =
                    waiting.on == Waiting::On::Chest ? m_chests[waiting.id].waiters : m_makers[waiting.id].waiters;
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
            if (!isListed({Giver::Kind::Line, id}, line.waiting) ||
                (line.waiting.on != Waiting::On::Nothing && !line.belt.FrontAtEnd()))
            {
                return name + "it waits for something that won't wake it";
            }
        }
        for (std::uint32_t id = 0; id < m_miners.size(); ++id)
        {
            const Miner &miner = m_miners[id];
            const std::string name = "miner " + std::to_string(id) + ": ";
            if (!isListed({Giver::Kind::Miner, id}, miner.waiting) ||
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
        for (std::uint32_t id = 0; id < m_makers.size(); ++id)
        {
            const Maker &maker = m_makers[id];
            const std::string name = "maker " + std::to_string(id) + ": ";
            if (maker.piece == NoPiece)
            {
                if (m_makersAwake.Has(id) || !maker.waiters.empty() || !maker.in.empty() || !maker.out.empty())
                {
                    return name + "it is gone, but not all of it";
                }
                continue;
            }
            if (maker.doneAt != 0 && !HasAll(maker))
            {
                return name + "it makes something without having what that needs";
            }
            if (!m_makersAwake.Has(id) && maker.doneAt <= m_step && HasAll(maker) && !IsFull(maker))
            {
                return name + "asleep with something to do";
            }
        }
        for (std::uint32_t id = 0; id < m_arms.size(); ++id)
        {
            const Arm &arm = m_arms[id];
            const std::string name = "arm " + std::to_string(id) + ": ";
            const bool isWaiting = arm.waiting.on != Waiting::On::Nothing;
            if (!isListed({Giver::Kind::Arm, id}, arm.waiting) || (isWaiting && arm.doneAt != 0))
            {
                return name + "it waits for something that won't wake it";
            }
            if (arm.piece != NoPiece && !m_armsAwake.Has(id) && arm.doneAt <= m_step &&
                (!isWaiting || (arm.held == None && FindTakable(arm).item != None)))
            {
                return name + "asleep with something to do";
            }
        }
        return {};
    }
} // namespace imhotep::gridsim
