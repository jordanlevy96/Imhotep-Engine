/** @file GridSimLua.cpp Machine files in Lua, and the GridSim type for scripts. */
#include "gridsim/GridSimLua.h"
#include "gridsim/GridRoute.h"
#include "gridsim/GridWalker.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

namespace imhotep::gridsim
{
    namespace
    {
        constexpr const char *TurnNames[] = {"north", "east", "south", "west"};

        /// A mistake in a script or a machine file. Lua shows it with the line that made the call.
        [[noreturn]] void Fail(const std::string &message)
        {
            throw sol::error("GridSim: " + message);
        }

        int WholeNumber(const sol::object &value, const std::string &what)
        {
            if (value.get_type() == sol::type::number)
            {
                const double number = value.as<double>();
                if (number == std::floor(number) && std::abs(number) <= 1e9)
                {
                    return static_cast<int>(number);
                }
            }
            Fail(what + " must be a whole number");
        }

        double Number(const sol::object &value, const std::string &what)
        {
            if (value.get_type() != sol::type::number)
            {
                Fail(what + " must be a number");
            }
            return value.as<double>();
        }

        std::string Text(const sol::object &value, const std::string &what)
        {
            if (value.get_type() != sol::type::string)
            {
                Fail(what + " must be a text");
            }
            return value.as<std::string>();
        }

        // --------------------------------------------------------------------
        // Machine files
        // --------------------------------------------------------------------

        /// Two whole numbers, as in {2, 3}.
        TilePos Pair(const sol::object &value, const std::string &what)
        {
            if (value.get_type() != sol::type::table || value.as<sol::table>().size() != 2)
            {
                Fail(what + " must be two numbers, like {2, 3}");
            }
            const sol::table pair = value.as<sol::table>();
            return {WholeNumber(pair[1], what), WholeNumber(pair[2], what)};
        }

        /// Every field must be one of these, so that a spelling mistake doesn't go unseen.
        void CheckFields(const sol::table &table, const std::string &where, std::initializer_list<const char *> known)
        {
            for (const auto &entry : table)
            {
                const std::string name = entry.first.get_type() == sol::type::string ? entry.first.as<std::string>()
                                                                                     : "a value without a name";
                if (std::find(known.begin(), known.end(), name) == known.end())
                {
                    std::string list;
                    for (const char *field : known)
                    {
                        list += (list.empty() ? "" : ", ") + std::string(field);
                    }
                    Fail(where + " has an unknown field: " + name + ". It can have " + list);
                }
            }
        }

        /// The list at a key, or an empty one.
        sol::table ListAt(const sol::table &file, const char *key)
        {
            const sol::object list = file[key];
            if (list.get_type() == sol::type::lua_nil || list.get_type() == sol::type::none)
            {
                return sol::state_view(file.lua_state()).create_table();
            }
            if (list.get_type() != sol::type::table)
            {
                Fail(std::string(key) + " must be a list");
            }
            return list.as<sol::table>();
        }

        int Steps(const sol::object &value, const std::string &what)
        {
            const double seconds = Number(value, what);
            if (!(seconds > 0.0 && seconds <= 86400.0))
            {
                Fail(what + " must be more than 0, and at most a day");
            }
            return std::max(1, static_cast<int>(std::lround(seconds * StepsPerSecond)));
        }

        /// Items by name with their numbers, as in { stone = 3 }.
        std::vector<ItemStack> Stacks(const sol::object &value, const std::string &what, const Catalog &catalog)
        {
            if (value.get_type() != sol::type::table)
            {
                Fail(what + " must be items with their numbers, like { stone = 3 }");
            }
            std::vector<ItemStack> stacks;
            for (const auto &entry : value.as<sol::table>())
            {
                const std::string name = Text(entry.first, "an item's name in " + what);
                const ItemID item = catalog.FindItem(name);
                if (item == None)
                {
                    Fail(what + ": there is no item called '" + name + "'");
                }
                const int count = WholeNumber(entry.second, what + ": the number of '" + name + "'");
                stacks.push_back({item, static_cast<std::uint32_t>(std::max(count, 0))});
            }
            return stacks;
        }

        Recipe ReadRecipe(const sol::object &entry, std::size_t number, const Catalog &catalog)
        {
            if (entry.get_type() != sol::type::table)
            {
                Fail("recipe " + std::to_string(number) + " must be a table");
            }
            const sol::table table = entry.as<sol::table>();
            Recipe recipe;
            recipe.name = Text(table["name"], "the name of recipe " + std::to_string(number));
            const std::string where = "recipe '" + recipe.name + "'";
            CheckFields(table, where, {"name", "takes", "gives", "seconds", "game"});
            recipe.takes = Stacks(table["takes"], where + ": takes", catalog);
            recipe.gives = Stacks(table["gives"], where + ": gives", catalog);
            recipe.steps = Steps(table["seconds"], where + ": seconds");
            return recipe;
        }

        PieceType ReadPiece(const sol::object &entry, std::size_t number, const Catalog &catalog)
        {
            if (entry.get_type() != sol::type::table)
            {
                Fail("piece " + std::to_string(number) + " must be a table");
            }
            const sol::table table = entry.as<sol::table>();
            PieceType type;
            type.name = Text(table["name"], "the name of piece " + std::to_string(number));
            const std::string where = "'" + type.name + "'";
            const auto field = [&where](const char *name)
            {
                return where + ": " + name;
            };

            const std::string kind = Text(table["kind"], field("kind"));
            if (kind == "belt")
            {
                type.kind = PieceKind::Belt;
                CheckFields(table, where, {"name", "kind", "speed", "game"});
                // An item takes ItemUnits of belt and there are StepsPerSecond steps in a second. Both are 60.
                static_assert(ItemUnits == StepsPerSecond);
                type.beltSpeed = WholeNumber(table["speed"], field("speed (items a second)"));
            }
            else if (kind == "miner")
            {
                type.kind = PieceKind::Miner;
                CheckFields(table, where, {"name", "kind", "size", "seconds", "outlet", "game"});
                type.mineSteps = Steps(table["seconds"], field("seconds"));
                type.outlet = Pair(table["outlet"], field("outlet"));
            }
            else if (kind == "chest")
            {
                type.kind = PieceKind::Chest;
                CheckFields(table, where, {"name", "kind", "size", "capacity", "game"});
                type.capacity = WholeNumber(table["capacity"], field("capacity"));
            }
            else if (kind == "maker")
            {
                type.kind = PieceKind::Maker;
                CheckFields(table, where, {"name", "kind", "size", "recipes", "holds", "game"});
                const sol::table recipes = ListAt(table, "recipes");
                for (std::size_t i = 1; i <= recipes.size(); ++i)
                {
                    const std::string name = Text(recipes[i], field("a recipe"));
                    type.recipes.push_back(catalog.FindRecipe(name));
                    if (type.recipes.back() == None)
                    {
                        Fail(field("there is no recipe called '") + name + "'");
                    }
                }
                if (const sol::object holds = table["holds"]; holds.get_type() != sol::type::lua_nil)
                {
                    type.holds = WholeNumber(holds, field("holds"));
                }
            }
            else if (kind == "arm")
            {
                type.kind = PieceKind::Arm;
                CheckFields(table, where, {"name", "kind", "seconds", "game"});
                type.armSteps = Steps(table["seconds"], field("seconds"));
            }
            else
            {
                Fail(field("kind must be belt, miner, chest, maker or arm, not '") + kind + "'");
            }
            if (const sol::object size = table["size"];
                type.kind != PieceKind::Belt && size.get_type() != sol::type::lua_nil)
            {
                const TilePos tiles = Pair(size, field("size"));
                type.width = tiles.x;
                type.height = tiles.y;
            }
            return type;
        }

        void ReadFile(const sol::table &file, Catalog &catalog)
        {
            CheckFields(file, "the file", {"items", "recipes", "pieces"});
            std::string error;
            const sol::table items = ListAt(file, "items");
            for (std::size_t i = 1; i <= items.size(); ++i)
            {
                if (catalog.AddItem(Text(items[i], "item " + std::to_string(i)), error) == None)
                {
                    Fail(error);
                }
            }
            const sol::table recipes = ListAt(file, "recipes");
            for (std::size_t i = 1; i <= recipes.size(); ++i)
            {
                if (catalog.AddRecipe(ReadRecipe(recipes[i], i, catalog), error) == None)
                {
                    Fail(error);
                }
            }
            const sol::table pieces = ListAt(file, "pieces");
            for (std::size_t i = 1; i <= pieces.size(); ++i)
            {
                if (catalog.AddPiece(ReadPiece(pieces[i], i, catalog), error) == None)
                {
                    Fail(error);
                }
            }
        }

        // --------------------------------------------------------------------
        // The GridSim type
        // --------------------------------------------------------------------

        /// Checked by hand, because a call with a dot in place of a colon would otherwise crash.
        GridSim &Self(const sol::object &self)
        {
            if (!self.is<GridSim>())
            {
                Fail("call it with a colon, like grid:Step()");
            }
            return self.as<GridSim &>();
        }

        TilePos Tile(const sol::object &x, const sol::object &y)
        {
            return {WholeNumber(x, "x"), WholeNumber(y, "y")};
        }

        Direction TurnFrom(const sol::object &value)
        {
            if (value.get_type() == sol::type::lua_nil || value.get_type() == sol::type::none)
            {
                return Direction::North;
            }
            if (value.get_type() == sol::type::string)
            {
                const auto found = std::find(std::begin(TurnNames), std::end(TurnNames), value.as<std::string>());
                if (found != std::end(TurnNames))
                {
                    return static_cast<Direction>(found - std::begin(TurnNames));
                }
            }
            Fail("a turn must be north, east, south or west");
        }

        ItemID ItemFrom(const GridSim &sim, const sol::object &value)
        {
            const std::string name = Text(value, "an item's name");
            const ItemID item = sim.Types().FindItem(name);
            if (item == None)
            {
                Fail("there is no item called '" + name + "'");
            }
            return item;
        }

        TypeID PieceFrom(const GridSim &sim, const sol::object &value)
        {
            const std::string name = Text(value, "a piece's name");
            const TypeID type = sim.Types().FindPiece(name);
            if (type == None)
            {
                Fail("there is no piece called '" + name + "'");
            }
            return type;
        }

        std::uint32_t Amount(const sol::object &value)
        {
            const int amount = WholeNumber(value, "a number of items");
            if (amount < 0)
            {
                Fail("a number of items can't be negative");
            }
            return static_cast<std::uint32_t>(amount);
        }

        /// Items by name, as in { stone = 3 }.
        sol::table ToTable(const GridSim &sim, const std::vector<ItemStack> &stacks, sol::this_state state)
        {
            sol::table table = sol::state_view(state).create_table();
            for (const ItemStack &stack : stacks)
            {
                table[sim.Types().ItemName(stack.item)] = stack.count;
            }
            return table;
        }

        const char *NameOf(EditResult result)
        {
            switch (result)
            {
            case EditResult::OffGrid:
                return "off the grid";
            case EditResult::Occupied:
                return "occupied";
            case EditResult::Empty:
                return "empty";
            case EditResult::UnknownType:
                return "unknown type";
            case EditResult::WrongRecipe:
                return "not its recipe";
            case EditResult::Done:
                break;
            }
            return "done";
        }

        /// true and the items left over, or false and the reason.
        std::tuple<bool, sol::object> Answer(const GridSim &sim, EditResult result, const std::vector<ItemStack> &left,
                                             sol::this_state state)
        {
            if (result == EditResult::Done)
            {
                return {true, ToTable(sim, left, state)};
            }
            return {false, sol::make_object(state, NameOf(result))};
        }

        /// Types from the table of a machine file, or from a list of such tables.
        std::shared_ptr<const Catalog> CatalogFrom(const sol::object &machines)
        {
            if (machines.get_type() != sol::type::table)
            {
                Fail("the first argument must be the table from a machine file, or a list of them");
            }
            const sol::table table = machines.as<sol::table>();
            auto catalog = std::make_shared<Catalog>();
            if (table.size() == 0)
            {
                ReadFile(table, *catalog);
            }
            for (std::size_t i = 1; i <= table.size(); ++i)
            {
                const sol::object file = table[i];
                if (file.get_type() != sol::type::table)
                {
                    Fail("machine file " + std::to_string(i) + " must be a table");
                }
                ReadFile(file.as<sol::table>(), *catalog);
            }
            return catalog;
        }

        std::shared_ptr<GridSim> Create(const sol::object &machines, const sol::object &width,
                                        const sol::object &height)
        {
            const auto catalog = CatalogFrom(machines);
            const TilePos size{WholeNumber(width, "the width"), WholeNumber(height, "the height")};
            constexpr int MaxSide = GridSim::MaxSide;
            if (size.x < 1 || size.y < 1 || size.x > MaxSide || size.y > MaxSide)
            {
                Fail("the grid must be from 1 to " + std::to_string(MaxSide) + " tiles each way");
            }
            return std::make_shared<GridSim>(catalog, size.x, size.y);
        }
    } // namespace

    bool ReadMachines(const sol::table &file, Catalog &catalog, std::string &error)
    {
        try
        {
            ReadFile(file, catalog);
            return true;
        }
        catch (const sol::error &mistake)
        {
            error = mistake.what();
            return false;
        }
    }

    namespace
    {
        GridWalker &WalkerFrom(const sol::object &self)
        {
            if (!self.is<GridWalker>())
            {
                Fail("call it with a colon, like walker:Walk(...)");
            }
            return self.as<GridWalker &>();
        }

        /// A length or place in tiles, as a whole number of units.
        int Units(const sol::object &tiles, const std::string &what)
        {
            const double units = Number(tiles, what) * TileUnits;
            if (!(std::abs(units) <= 1e8))
            {
                Fail(what + " is too large");
            }
            return static_cast<int>(std::lround(units));
        }

        GridRoute &RouteFrom(const sol::object &self)
        {
            if (!self.is<GridRoute>())
            {
                Fail("this needs a route, as GridRoutes gives it");
            }
            return self.as<GridRoute &>();
        }

        /// A finder with the grid it was made for.
        struct Routes
        {
            std::shared_ptr<GridSim> sim;
            RouteFinder finder;
        };

        Routes &RoutesFrom(const sol::object &self)
        {
            if (!self.is<Routes>())
            {
                Fail("call it with a colon, like routes:Beside(...)");
            }
            return self.as<Routes &>();
        }

        std::shared_ptr<Routes> MakeRoutes(const sol::object &grid, int limit)
        {
            const GridSim &sim = Self(grid); // says so if it is something else
            return std::make_shared<Routes>(Routes{grid.as<std::shared_ptr<GridSim>>(), RouteFinder(sim, limit)});
        }

        sol::object ToObject(std::optional<GridRoute> route, sol::this_state state)
        {
            return route ? sol::make_object(state, std::move(*route)) : sol::object(sol::lua_nil);
        }

        void RegisterRoutes(sol::state_view lua)
        {
            using Object = sol::object;
            auto route = lua.new_usertype<GridRoute>("GridRoute", sol::no_constructor);
            route["unpack"] = [](Object text, sol::this_state state)
            {
                return ToObject(GridRoute::Unpack(Text(text, "a packed route")), state);
            };
            route["Pack"] = [](Object self)
            {
                return RouteFrom(self).Pack();
            };

            auto type = lua.new_usertype<Routes>("GridRoutes", sol::no_constructor);
            type["new"] = sol::factories([](Object grid) { return MakeRoutes(grid, RouteFinder::DefaultLimit); },
                                         [](Object grid, Object limit)
                                         { return MakeRoutes(grid, WholeNumber(limit, "the limit")); });
            type["Onto"] = [](Object self, Object walker, Object x, Object y, sol::this_state state)
            {
                Routes &routes = RoutesFrom(self);
                return ToObject(routes.finder.Onto(*routes.sim, WalkerFrom(walker).Tile(), Tile(x, y)), state);
            };
            type["Beside"] =
                [](Object self, Object walker, Object x, Object y, Object width, Object height, sol::this_state state)
            {
                Routes &routes = RoutesFrom(self);
                return ToObject(
                    routes.finder.Beside(*routes.sim, WalkerFrom(walker).Tile(), Tile(x, y), Tile(width, height)),
                    state);
            };
            type["BesideItem"] = [](Object self, Object walker, Object item,
                                    sol::this_state state) -> std::tuple<Object, sol::optional<int>, sol::optional<int>>
            {
                Routes &routes = RoutesFrom(self);
                PieceID piece = NoPiece;
                auto found = routes.finder.BesideItem(*routes.sim, WalkerFrom(walker).Tile(),
                                                      ItemFrom(*routes.sim, item), piece);
                if (!found)
                {
                    return {sol::lua_nil, sol::nullopt, sol::nullopt};
                }
                const TilePos at = routes.sim->Get(piece).at;
                return {ToObject(std::move(found), state), at.x, at.y};
            };
        }

        void RegisterWalker(sol::state_view lua)
        {
            using Object = sol::object;
            auto type = lua.new_usertype<GridWalker>("GridWalker", sol::no_constructor);
            type["new"] = sol::factories(
                [](Object x, Object y, Object size)
                {
                    const int side = Units(size, "the size");
                    if (side < 2 || side > 100 * TileUnits)
                    {
                        Fail("the size must be more than 0, and at most 100 tiles");
                    }
                    // An even number has a middle.
                    return std::make_shared<GridWalker>(GridWalker{Units(x, "x"), Units(y, "y"), side / 2 * 2});
                });
            type["GetPosition"] = [](Object self)
            {
                const GridWalker &walker = WalkerFrom(self);
                return std::make_tuple(static_cast<double>(walker.x) / TileUnits,
                                       static_cast<double>(walker.y) / TileUnits);
            };
            type["SetPosition"] = [](Object self, Object x, Object y)
            {
                GridWalker &walker = WalkerFrom(self);
                walker.x = Units(x, "x");
                walker.y = Units(y, "y");
            };
            type["Walk"] = [](Object self, Object sim, Object wayX, Object wayY, Object speed)
            {
                GridWalker &walker = WalkerFrom(self);
                const double x = Number(wayX, "the way along x");
                const double y = Number(wayY, "the way along y");
                const double length = std::hypot(x, y);
                const double step = Number(speed, "the speed (tiles a second)") * TileUnits / StepsPerSecond;
                if (!(length > 0.0) || !(step > 0.0 && step <= 100.0 * TileUnits))
                {
                    return false;
                }
                return walker.Move(Self(sim), static_cast<int>(std::lround(x / length * step)),
                                   static_cast<int>(std::lround(y / length * step)));
            };
            type["Follow"] = [](Object self, Object sim, Object route, Object speed)
            {
                GridWalker &walker = WalkerFrom(self);
                const double distance = Number(speed, "the speed (tiles a second)") * TileUnits / StepsPerSecond;
                if (!(distance >= 0.0 && distance <= 100.0 * TileUnits))
                {
                    Fail("the speed must be from 0 to 6000 tiles a second");
                }
                const WalkState state =
                    Follow(walker, Self(sim), RouteFrom(route), static_cast<int>(std::lround(distance)));
                constexpr const char *names[] = {"walking", "there", "blocked"};
                return std::make_tuple(names[static_cast<int>(state)], static_cast<double>(walker.x) / TileUnits,
                                       static_cast<double>(walker.y) / TileUnits);
            };
            type["IsOn"] = [](Object self, Object x, Object y, Object width, Object height)
            {
                return WalkerFrom(self).IsOn(Tile(x, y), Tile(width, height));
            };
            type["Reaches"] = [](Object self, Object x, Object y, Object width, Object height, Object reach)
            {
                return WalkerFrom(self).Reaches(Tile(x, y), Tile(width, height), Units(reach, "the reach"));
            };
        }
    } // namespace

    void RegisterGridSim(sol::state_view lua)
    {
        RegisterWalker(lua);
        RegisterRoutes(lua);
        using Object = sol::object;
        auto grid = lua.new_usertype<GridSim>("GridSim", sol::no_constructor);
        grid["new"] = sol::factories(&Create);

        grid["load"] = [](Object machines, Object saved, sol::this_state state) -> std::tuple<Object, Object>
        {
            std::string error;
            std::shared_ptr<GridSim> loaded = GridSim::Load(CatalogFrom(machines), Text(saved, "a saved grid"), error);
            if (!loaded)
            {
                return {sol::lua_nil, sol::make_object(state, error)};
            }
            return {sol::make_object(state, std::move(loaded)), sol::lua_nil};
        };
        grid["Save"] = [](Object self)
        {
            return Self(self).Save();
        };

        grid["Step"] = [](Object self)
        {
            Self(self).Step();
        };
        grid["GetSize"] = [](Object self)
        {
            return std::make_tuple(Self(self).Width(), Self(self).Height());
        };

        grid["CanPlace"] = [](Object self, Object piece, Object x, Object y, Object turn)
        {
            const GridSim &sim = Self(self);
            const TypeID type = PieceFrom(sim, piece);
            const EditResult result = sim.CanPlace(type, Tile(x, y), TurnFrom(turn));
            return std::make_tuple(result == EditResult::Done, std::string(NameOf(result)));
        };
        grid["Place"] = [](Object self, Object piece, Object x, Object y, Object turn, sol::this_state state)
        {
            GridSim &sim = Self(self);
            std::vector<ItemStack> left;
            const TypeID type = PieceFrom(sim, piece);
            const EditResult result = sim.Place(type, Tile(x, y), TurnFrom(turn), left);
            return Answer(sim, result, left, state);
        };
        grid["Turn"] = [](Object self, Object x, Object y, Object turn, sol::this_state state)
        {
            GridSim &sim = Self(self);
            std::vector<ItemStack> left;
            const EditResult result = sim.Turn(Tile(x, y), TurnFrom(turn), left);
            return Answer(sim, result, left, state);
        };
        grid["Remove"] = [](Object self, Object x, Object y, sol::this_state state)
        {
            GridSim &sim = Self(self);
            std::vector<ItemStack> left;
            const EditResult result = sim.Remove(Tile(x, y), left);
            return Answer(sim, result, left, state);
        };

        grid["SizeOf"] = [](Object self, Object piece, Object turn)
        {
            const PieceType &pieceType = Self(self).Types().Piece(PieceFrom(Self(self), piece));
            const TilePos size = FootprintSize(pieceType, TurnFrom(turn));
            return std::make_tuple(size.x, size.y);
        };
        grid["OutletOf"] = [](Object self, Object piece, Object x, Object y,
                              Object turn) -> std::tuple<sol::optional<int>, sol::optional<int>>
        {
            const PieceType &pieceType = Self(self).Types().Piece(PieceFrom(Self(self), piece));
            if (pieceType.kind != PieceKind::Miner)
            {
                return {};
            }
            const TilePos outlet = Tile(x, y) + TurnedTile(pieceType, pieceType.outlet, TurnFrom(turn));
            return {outlet.x, outlet.y};
        };
        grid["KindOf"] = [](Object self, Object piece)
        {
            constexpr const char *names[] = {"belt", "miner", "chest", "maker", "arm"};
            const PieceType &pieceType = Self(self).Types().Piece(PieceFrom(Self(self), piece));
            return std::string(names[static_cast<int>(pieceType.kind)]);
        };
        grid["IsInTheWay"] = [](Object self, Object x, Object y)
        {
            return Self(self).IsInTheWay(Tile(x, y));
        };

        grid["At"] = [](Object self, Object x, Object y, sol::this_state state) -> sol::object
        {
            const GridSim &sim = Self(self);
            const PieceID id = sim.At(Tile(x, y));
            if (id == NoPiece)
            {
                return sol::lua_nil;
            }
            const Piece &piece = sim.Get(id);
            sol::table table = sol::state_view(state).create_table();
            table["name"] = sim.Types().Piece(piece.type).name;
            table["x"] = piece.at.x;
            table["y"] = piece.at.y;
            table["turn"] = TurnNames[static_cast<int>(piece.turn)];
            return table;
        };

        grid["SetDeposit"] = [](Object self, Object x, Object y, Object item, Object amount)
        {
            GridSim &sim = Self(self);
            const TilePos at = Tile(x, y);
            if (item.get_type() == sol::type::lua_nil || item.get_type() == sol::type::none)
            {
                sim.SetDeposit(at, {});
                return;
            }
            const bool endless = amount.get_type() == sol::type::lua_nil || amount.get_type() == sol::type::none;
            sim.SetDeposit(at, {ItemFrom(sim, item), endless ? Deposit::Endless : Amount(amount)});
        };
        grid["GetDeposit"] = [](Object self, Object x, Object y, sol::this_state state) -> std::tuple<Object, Object>
        {
            const GridSim &sim = Self(self);
            const Deposit deposit = sim.DepositAt(Tile(x, y));
            if (deposit.amount == 0)
            {
                return {sol::lua_nil, sol::lua_nil};
            }
            const double amount =
                deposit.amount == Deposit::Endless ? std::numeric_limits<double>::infinity() : deposit.amount;
            return {sol::make_object(state, sim.Types().ItemName(deposit.item)), sol::make_object(state, amount)};
        };

        grid["PutIn"] = [](Object self, Object x, Object y, Object item, Object count)
        {
            GridSim &sim = Self(self);
            return sim.PutIn(Tile(x, y), ItemFrom(sim, item), Amount(count));
        };
        grid["TakeOut"] = [](Object self, Object x, Object y, Object item, Object count)
        {
            GridSim &sim = Self(self);
            return sim.TakeOut(Tile(x, y), ItemFrom(sim, item), Amount(count));
        };
        grid["RoomFor"] = [](Object self, Object x, Object y, Object item)
        {
            const GridSim &sim = Self(self);
            return sim.RoomFor(Tile(x, y), ItemFrom(sim, item));
        };
        grid["Offers"] = [](Object self, Object x, Object y, Object item)
        {
            const GridSim &sim = Self(self);
            return sim.Offers(Tile(x, y), ItemFrom(sim, item));
        };
        grid["Contents"] = [](Object self, Object x, Object y, sol::this_state state)
        {
            const GridSim &sim = Self(self);
            return ToTable(sim, sim.Contents(Tile(x, y)), state);
        };
        grid["ItemsIn"] = [](Object self, Object x, Object y, Object toX, Object toY, sol::this_state state)
        {
            const GridSim &sim = Self(self);
            std::vector<BeltItem> items;
            sim.ItemsIn(Tile(x, y), Tile(toX, toY), items);
            sol::table list = sol::state_view(state).create_table(static_cast<int>(items.size()), 0);
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                list[i + 1] = sol::state_view(state).create_table_with("x", items[i].x, "y", items[i].y, "item",
                                                                       sim.Types().ItemName(items[i].item));
            }
            return list;
        };
        grid["GetBelt"] = [](Object self, Object x, Object y)
        {
            return std::string(Self(self).IsBeltRunning(Tile(x, y)) ? "running" : "stopped");
        };
        grid["GetMiner"] = [](Object self, Object x, Object y)
        {
            const GridSim &sim = Self(self);
            const TilePos at = Tile(x, y);
            constexpr const char *names[] = {"mining", "blocked", "empty"};
            return std::make_tuple(std::string(names[static_cast<int>(sim.StateOfMiner(at))]), sim.MinerProgress(at));
        };
        grid["GetMaker"] = [](Object self, Object x, Object y, sol::this_state state)
        {
            const GridSim &sim = Self(self);
            const MakerInfo maker = sim.MakerAt(Tile(x, y));
            constexpr const char *names[] = {"no recipe", "making", "waiting", "full"};
            const Object recipe = maker.recipe == None
                                      ? Object(sol::lua_nil)
                                      : sol::make_object(state, sim.Types().GetRecipe(maker.recipe).name);
            return std::make_tuple(std::string(names[static_cast<int>(maker.state)]), maker.progress, recipe);
        };
        grid["SetRecipe"] = [](Object self, Object x, Object y, Object recipe, sol::this_state state)
        {
            GridSim &sim = Self(self);
            RecipeID id = None;
            if (recipe.get_type() != sol::type::lua_nil && recipe.get_type() != sol::type::none)
            {
                const std::string name = Text(recipe, "a recipe's name");
                id = sim.Types().FindRecipe(name);
                if (id == None)
                {
                    Fail("there is no recipe called '" + name + "'");
                }
            }
            std::vector<ItemStack> left;
            const EditResult result = sim.SetRecipe(Tile(x, y), id, left);
            return Answer(sim, result, left, state);
        };
        grid["GetArm"] = [](Object self, Object x, Object y, sol::this_state state)
        {
            const GridSim &sim = Self(self);
            const ArmInfo arm = sim.ArmAt(Tile(x, y));
            constexpr const char *names[] = {"waiting", "bringing", "blocked", "returning"};
            const Object item =
                arm.item == None ? Object(sol::lua_nil) : sol::make_object(state, sim.Types().ItemName(arm.item));
            return std::make_tuple(std::string(names[static_cast<int>(arm.state)]), arm.across, item);
        };
    }
} // namespace imhotep::gridsim
