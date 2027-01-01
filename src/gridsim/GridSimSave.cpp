/**
 * @file GridSimSave.cpp
 * @brief Saves a running grid simulation as bytes, and makes one from them
 *
 * Layout: "IMGS", format version, names of the types, the grid, a checksum. Version 2 added the makers and arms at
 * the end of the grid. Numbers are written seven
 * bits to a byte, small ones first, so the file is the same on every machine. Who is asleep and what
 * for isn't saved: everything is awake after loading, which changes nothing but the cost of one step.
 */
#include "gridsim/GridSim.h"

#include <algorithm>

namespace imhotep::gridsim
{
    namespace
    {
        constexpr char Mark[4] = {'I', 'M', 'G', 'S'};
        constexpr std::uint64_t FormatVersion = 2;
        constexpr std::size_t ChecksumBytes = 8;

        std::uint64_t Checksum(const char *bytes, std::size_t count)
        {
            std::uint64_t sum = 14695981039346656037ull; // FNV-1a
            for (std::size_t i = 0; i < count; ++i)
            {
                sum = (sum ^ static_cast<unsigned char>(bytes[i])) * 1099511628211ull;
            }
            return sum;
        }

        class Writer
        {
        public:
            void Number(std::uint64_t value)
            {
                for (; value >= 128; value >>= 7)
                {
                    m_bytes.push_back(static_cast<char>(value | 128));
                }
                m_bytes.push_back(static_cast<char>(value));
            }
            void Text(const std::string &text)
            {
                Number(text.size());
                m_bytes += text;
            }
            void Numbers(const std::vector<std::uint32_t> &values)
            {
                Number(values.size());
                for (const std::uint32_t value : values)
                {
                    Number(value);
                }
            }
            void Stacks(const std::vector<ItemStack> &stacks)
            {
                Number(stacks.size());
                for (const ItemStack &stack : stacks)
                {
                    Number(stack.item);
                    Number(stack.count);
                }
            }
            /// The steps until something is done, and one more; 0 for never.
            void Alarm(std::uint64_t doneAt, std::uint64_t step) { Number(doneAt == 0 ? 0 : doneAt - step + 1); }
            std::string &Bytes() { return m_bytes; }

        private:
            std::string m_bytes;
        };

        /// Thrown for anything a saved grid can't have. Only inside this file.
        struct Broken
        {
            std::string reason = "the saved grid is damaged";
        };

        class Reader
        {
        public:
            Reader(const char *bytes, std::size_t count) : m_at(bytes), m_end(bytes + count) {}

            std::uint64_t Number()
            {
                std::uint64_t value = 0;
                for (int shift = 0; shift < 64; shift += 7)
                {
                    const auto byte = static_cast<unsigned char>(Byte());
                    value |= static_cast<std::uint64_t>(byte & 127) << shift;
                    if (byte < 128)
                    {
                        return value;
                    }
                }
                throw Broken{};
            }
            std::uint64_t Number(std::uint64_t max)
            {
                const std::uint64_t value = Number();
                if (value > max)
                {
                    throw Broken{};
                }
                return value;
            }
            std::uint32_t Small(std::uint64_t max = std::numeric_limits<std::uint32_t>::max())
            {
                return static_cast<std::uint32_t>(Number(max));
            }
            /// How many entries follow. Each takes a byte or more, so a wrong count can't ask for endless memory.
            std::size_t Count()
            {
                const std::uint64_t count = Number();
                if (count > static_cast<std::uint64_t>(m_end - m_at))
                {
                    throw Broken{};
                }
                return static_cast<std::size_t>(count);
            }
            std::string Text()
            {
                const std::size_t size = Count();
                const std::string text(m_at, size);
                m_at += size;
                return text;
            }
            std::vector<std::uint32_t> Numbers()
            {
                std::vector<std::uint32_t> values(Count());
                for (std::uint32_t &value : values)
                {
                    value = Small();
                }
                return values;
            }
            bool AtEnd() const { return m_at == m_end; }

        private:
            char Byte()
            {
                if (m_at == m_end)
                {
                    throw Broken{};
                }
                return *m_at++;
            }

            const char *m_at;
            const char *m_end;
        };

        /// Numbers of a save's types in the catalog of today.
        class TypeNumbers
        {
        public:
            void Add(const std::string &name, std::uint16_t number)
            {
                m_names.push_back(name);
                m_numbers.push_back(number);
            }
            std::uint16_t Read(Reader &reader) const
            {
                const std::uint32_t saved = reader.Small(m_names.size());
                if (saved == 0)
                {
                    throw Broken{};
                }
                if (m_numbers[saved - 1] == None)
                {
                    throw Broken{"the saved grid has '" + m_names[saved - 1] + "', which no longer exists"};
                }
                return m_numbers[saved - 1];
            }
            /// @param gone True for one that no longer exists
            std::uint16_t ReadIfAny(Reader &reader, bool &gone) const
            {
                const std::uint32_t saved = reader.Small(m_names.size());
                const std::uint16_t number = saved == 0 ? None : m_numbers[saved - 1];
                gone = saved != 0 && number == None;
                return number;
            }

        private:
            std::vector<std::string> m_names;
            std::vector<std::uint16_t> m_numbers;
        };

        /// @param total Gets the number of all items
        std::vector<ItemStack> ReadStacks(Reader &reader, const TypeNumbers &items, std::uint32_t &total)
        {
            std::vector<ItemStack> stacks(reader.Count());
            std::uint64_t sum = 0;
            for (ItemStack &stack : stacks)
            {
                stack.item = items.Read(reader);
                stack.count = reader.Small();
                sum += stack.count;
            }
            if (sum > std::numeric_limits<std::uint32_t>::max())
            {
                throw Broken{};
            }
            total = static_cast<std::uint32_t>(sum);
            return stacks;
        }

        /// An item, or None. Unlike a recipe, an item that is gone can't be done without.
        ItemID ReadHeld(Reader &reader, const TypeNumbers &items)
        {
            Reader peek = reader;
            if (peek.Number() == 0)
            {
                reader = peek;
                return None;
            }
            return items.Read(reader);
        }

        /// The free list must hold exactly the entries that aren't in use, each once.
        template <typename InUse>
        std::vector<std::uint32_t> ReadFreeList(Reader &reader, std::size_t first, std::size_t count, InUse inUse)
        {
            std::vector<std::uint32_t> list = reader.Numbers();
            std::vector<bool> listed(count, false);
            for (const std::uint32_t id : list)
            {
                if (id < first || id >= count || listed[id] || inUse(id))
                {
                    throw Broken{};
                }
                listed[id] = true;
            }
            for (std::size_t id = first; id < count; ++id)
            {
                if (!inUse(static_cast<std::uint32_t>(id)) && !listed[id])
                {
                    throw Broken{};
                }
            }
            return list;
        }
    } // namespace

    std::string GridSim::Save() const
    {
        Writer out;
        out.Bytes().assign(Mark, sizeof(Mark));
        out.Number(FormatVersion);

        out.Number(m_catalog->ItemCount());
        for (std::size_t id = 1; id <= m_catalog->ItemCount(); ++id)
        {
            out.Text(m_catalog->ItemName(static_cast<ItemID>(id)));
        }
        out.Number(m_catalog->PieceCount());
        for (std::size_t id = 1; id <= m_catalog->PieceCount(); ++id)
        {
            out.Text(m_catalog->Piece(static_cast<TypeID>(id)).name);
        }

        out.Number(static_cast<std::uint64_t>(Width()));
        out.Number(static_cast<std::uint64_t>(Height()));
        out.Number(m_step);

        std::size_t deposits = 0;
        m_deposits.ForEachStored([&deposits](TilePos, const Deposit &deposit)
                                 { deposits += deposit.amount != 0 ? 1 : 0; });
        out.Number(deposits);
        m_deposits.ForEachStored(
            [&out](TilePos at, const Deposit &deposit)
            {
                if (deposit.amount != 0)
                {
                    out.Number(static_cast<std::uint64_t>(at.x));
                    out.Number(static_cast<std::uint64_t>(at.y));
                    out.Number(deposit.item);
                    out.Number(deposit.amount);
                }
            });

        out.Number(m_pieces.size());
        for (std::size_t id = 1; id < m_pieces.size(); ++id)
        {
            const Piece &piece = m_pieces[id];
            out.Number(piece.type);
            if (piece.type != None)
            {
                out.Number(static_cast<std::uint64_t>(piece.at.x));
                out.Number(static_cast<std::uint64_t>(piece.at.y));
                out.Number(static_cast<std::uint64_t>(piece.turn));
            }
        }
        out.Numbers(m_freePieces);

        out.Number(m_lines.size());
        for (const Line &line : m_lines)
        {
            out.Numbers(line.tiles);
            if (line.tiles.empty())
            {
                continue;
            }
            out.Number((line.belt.IsRing() ? 1 : 0) + (line.giveWay ? 2 : 0));
            out.Number(line.belt.Count());
            int before = -ItemUnits;
            line.belt.ForEachItem(
                [&](int distance, ItemID item)
                {
                    out.Number(static_cast<std::uint64_t>(distance - before - ItemUnits));
                    out.Number(item);
                    before = distance;
                });
        }
        out.Numbers(m_freeLines);

        out.Number(m_miners.size());
        for (const Miner &miner : m_miners)
        {
            out.Number(miner.piece);
            if (miner.piece != NoPiece)
            {
                out.Alarm(miner.doneAt, m_step);
                out.Number(miner.held);
                out.Number(miner.nextTile);
            }
        }
        out.Numbers(m_freeMiners);

        out.Number(m_chests.size());
        for (const Chest &chest : m_chests)
        {
            out.Number(chest.piece);
            if (chest.piece != NoPiece)
            {
                out.Stacks(chest.contents);
            }
        }
        out.Numbers(m_freeChests);

        out.Number(m_catalog->RecipeCount());
        for (std::size_t id = 1; id <= m_catalog->RecipeCount(); ++id)
        {
            out.Text(m_catalog->GetRecipe(static_cast<RecipeID>(id)).name);
        }
        out.Number(m_makers.size());
        for (const Maker &maker : m_makers)
        {
            out.Number(maker.piece);
            if (maker.piece != NoPiece)
            {
                out.Number(maker.recipe);
                out.Alarm(maker.doneAt, m_step);
                out.Stacks(maker.in);
                out.Stacks(maker.out);
            }
        }
        out.Numbers(m_freeMakers);

        out.Number(m_arms.size());
        for (const Arm &arm : m_arms)
        {
            out.Number(arm.piece);
            if (arm.piece != NoPiece)
            {
                out.Alarm(arm.doneAt, m_step);
                out.Number(arm.held);
            }
        }
        out.Numbers(m_freeArms);

        const std::uint64_t sum = Checksum(out.Bytes().data(), out.Bytes().size());
        for (std::size_t i = 0; i < ChecksumBytes; ++i)
        {
            out.Bytes().push_back(static_cast<char>(sum >> (8 * i)));
        }
        return std::move(out.Bytes());
    }

    std::unique_ptr<GridSim> GridSim::Load(std::shared_ptr<const Catalog> catalog, const std::string &saved,
                                           std::string &error)
    {
        try
        {
            if (saved.size() < sizeof(Mark) + ChecksumBytes || !std::equal(Mark, Mark + sizeof(Mark), saved.begin()))
            {
                throw Broken{"this isn't a saved grid"};
            }
            const std::size_t size = saved.size() - ChecksumBytes;
            Reader in(saved.data() + sizeof(Mark), size - sizeof(Mark));
            const std::uint64_t version = in.Number();
            if (version > FormatVersion)
            {
                throw Broken{"the grid was saved by a newer version"};
            }
            std::uint64_t sum = 0;
            for (std::size_t i = 0; i < ChecksumBytes; ++i)
            {
                sum |= static_cast<std::uint64_t>(static_cast<unsigned char>(saved[size + i])) << (8 * i);
            }
            if (sum != Checksum(saved.data(), size))
            {
                throw Broken{};
            }

            TypeNumbers items;
            TypeNumbers types;
            for (std::size_t left = in.Count(); left > 0; --left)
            {
                const std::string name = in.Text();
                items.Add(name, catalog->FindItem(name));
            }
            for (std::size_t left = in.Count(); left > 0; --left)
            {
                const std::string name = in.Text();
                types.Add(name, catalog->FindPiece(name));
            }

            const int width = static_cast<int>(in.Number(MaxSide));
            const int height = static_cast<int>(in.Number(MaxSide));
            if (width < 1 || height < 1)
            {
                throw Broken{};
            }
            auto sim = std::make_unique<GridSim>(catalog, width, height);
            sim->m_step = in.Number();

            const auto readTile = [&]
            {
                const int x = static_cast<int>(in.Number(static_cast<std::uint64_t>(width - 1)));
                const int y = static_cast<int>(in.Number(static_cast<std::uint64_t>(height - 1)));
                return TilePos{x, y};
            };
            for (std::size_t left = in.Count(); left > 0; --left)
            {
                const TilePos at = readTile();
                const ItemID item = items.Read(in);
                sim->m_deposits.Set(at, {item, in.Small()});
            }

            // Pieces. Their parts follow: `Loose` until one claims the piece.
            sim->m_pieces.resize(std::max<std::size_t>(in.Count(), 1));
            sim->m_looseItems.resize(sim->m_pieces.size());
            for (PieceID id = 1; id < sim->m_pieces.size(); ++id)
            {
                Reader peek = in;
                if (peek.Number() == 0)
                {
                    in = peek;
                    continue;
                }
                Piece &piece = sim->m_pieces[id];
                const TypeID type = types.Read(in);
                piece.at = readTile();
                piece.turn = static_cast<Direction>(in.Number(3));
                piece.part = Loose;
                const PieceType &pieceType = catalog->Piece(type);
                if (sim->CheckTiles(pieceType, piece.at, piece.turn, NoPiece) != EditResult::Done)
                {
                    throw Broken{"'" + pieceType.name + "' no longer fits where it was saved"};
                }
                piece.type = type;
                sim->SetTiles(piece, id);
            }
            sim->m_freePieces = ReadFreeList(in, 1, sim->m_pieces.size(),
                                             [&](std::uint32_t id) { return sim->m_pieces[id].type != None; });
            const auto claim = [&](PieceID id, PieceKind kind, std::uint32_t part) -> Piece &
            {
                if (id == NoPiece || id >= sim->m_pieces.size() || sim->m_pieces[id].part != Loose)
                {
                    throw Broken{};
                }
                if (sim->TypeOf(id).kind != kind)
                {
                    throw Broken{"'" + sim->TypeOf(id).name + "' was another kind of piece when the grid was saved"};
                }
                sim->m_pieces[id].part = part;
                return sim->m_pieces[id];
            };

            const auto readAlarm = [&](AlarmClock &alarms, std::uint32_t id) -> std::uint64_t
            {
                const std::uint64_t wait = in.Number();
                if (wait == 0)
                {
                    return 0;
                }
                alarms.Add(sim->m_step + wait - 1, id);
                return sim->m_step + wait - 1;
            };

            sim->m_lines.resize(in.Count());
            sim->m_linesAwake.Resize(sim->m_lines.size());
            for (std::uint32_t id = 0; id < sim->m_lines.size(); ++id)
            {
                Line &line = sim->m_lines[id];
                line.tiles = in.Numbers();
                if (line.tiles.empty())
                {
                    continue;
                }
                for (std::uint32_t place = 0; place < line.tiles.size(); ++place)
                {
                    claim(line.tiles[place], PieceKind::Belt, id).place = place;
                }
                const std::uint64_t flags = in.Number(3);
                line.giveWay = (flags & 2) != 0;
                const auto length = static_cast<std::uint64_t>(line.tiles.size()) * TileUnits;
                line.belt =
                    BeltLine(static_cast<int>(length), sim->TypeOf(line.tiles.front()).beltSpeed, (flags & 1) != 0);
                std::uint64_t distance = 0;
                for (std::size_t left = in.Count(); left > 0; --left)
                {
                    distance += in.Number(length);
                    if (distance > length)
                    {
                        throw Broken{};
                    }
                    line.belt.Append(static_cast<int>(distance), items.Read(in));
                    distance += ItemUnits;
                }
            }
            sim->m_freeLines = ReadFreeList(in, 0, sim->m_lines.size(),
                                            [&](std::uint32_t id) { return !sim->m_lines[id].tiles.empty(); });

            sim->m_miners.resize(in.Count());
            sim->m_minersAwake.Resize(sim->m_miners.size());
            for (std::uint32_t id = 0; id < sim->m_miners.size(); ++id)
            {
                Miner &miner = sim->m_miners[id];
                miner.piece = in.Small();
                if (miner.piece == NoPiece)
                {
                    continue;
                }
                claim(miner.piece, PieceKind::Miner, id);
                miner.doneAt = readAlarm(sim->m_minerAlarms, id);
                miner.held = ReadHeld(in, items);
                miner.nextTile = in.Small();
            }
            sim->m_freeMiners = ReadFreeList(in, 0, sim->m_miners.size(),
                                             [&](std::uint32_t id) { return sim->m_miners[id].piece != NoPiece; });

            sim->m_chests.resize(in.Count());
            for (std::uint32_t id = 0; id < sim->m_chests.size(); ++id)
            {
                Chest &chest = sim->m_chests[id];
                chest.piece = in.Small();
                if (chest.piece == NoPiece)
                {
                    continue;
                }
                claim(chest.piece, PieceKind::Chest, id);
                chest.contents = ReadStacks(in, items, chest.total);
            }
            sim->m_freeChests = ReadFreeList(in, 0, sim->m_chests.size(),
                                             [&](std::uint32_t id) { return sim->m_chests[id].piece != NoPiece; });

            if (version >= 2)
            {
                TypeNumbers recipes;
                for (std::size_t left = in.Count(); left > 0; --left)
                {
                    const std::string name = in.Text();
                    recipes.Add(name, catalog->FindRecipe(name));
                }
                sim->m_makers.resize(in.Count());
                sim->m_makersAwake.Resize(sim->m_makers.size());
                for (std::uint32_t id = 0; id < sim->m_makers.size(); ++id)
                {
                    Maker &maker = sim->m_makers[id];
                    maker.piece = in.Small();
                    if (maker.piece == NoPiece)
                    {
                        continue;
                    }
                    claim(maker.piece, PieceKind::Maker, id);
                    bool gone = false;
                    RecipeID recipe = recipes.ReadIfAny(in, gone);
                    maker.doneAt = readAlarm(sim->m_makerAlarms, id);
                    std::uint32_t total = 0;
                    maker.in = ReadStacks(in, items, total);
                    maker.out = ReadStacks(in, items, total);
                    // Recipes are for the game to change. What this one no longer takes can be taken out again.
                    const auto &can = sim->TypeOf(maker.piece).recipes;
                    if (gone || (recipe != None && std::find(can.begin(), can.end(), recipe) == can.end()))
                    {
                        recipe = can.size() == 1 ? can.front() : RecipeID{None};
                        maker.doneAt = 0;
                    }
                    sim->UseRecipe(maker, recipe);
                }
                sim->m_freeMakers = ReadFreeList(in, 0, sim->m_makers.size(),
                                                 [&](std::uint32_t id) { return sim->m_makers[id].piece != NoPiece; });

                sim->m_arms.resize(in.Count());
                sim->m_armsAwake.Resize(sim->m_arms.size());
                for (std::uint32_t id = 0; id < sim->m_arms.size(); ++id)
                {
                    Arm &arm = sim->m_arms[id];
                    arm.piece = in.Small();
                    if (arm.piece == NoPiece)
                    {
                        continue;
                    }
                    claim(arm.piece, PieceKind::Arm, id);
                    arm.doneAt = readAlarm(sim->m_armAlarms, id);
                    arm.held = ReadHeld(in, items);
                }
                sim->m_freeArms = ReadFreeList(in, 0, sim->m_arms.size(),
                                               [&](std::uint32_t id) { return sim->m_arms[id].piece != NoPiece; });
            }

            const bool allClaimed = std::none_of(sim->m_pieces.begin(), sim->m_pieces.end(), [](const Piece &piece)
                                                 { return piece.type != None && piece.part == Loose; });
            if (!in.AtEnd() || !allClaimed)
            {
                throw Broken{};
            }
            sim->WakeAll();
            if (!sim->FindMistake().empty())
            {
                throw Broken{};
            }
            return sim;
        }
        catch (const Broken &broken)
        {
            error = broken.reason;
            return nullptr;
        }
    }
} // namespace imhotep::gridsim
