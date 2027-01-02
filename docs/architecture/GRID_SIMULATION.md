# Grid simulation

Belts, miners, chests, arms and machines with recipes on a grid of tiles, for games with many machines. Try it from `build/` with `./imhotep --config ../res/conf/grid_demo.yaml`. The code is in `include/gridsim/` and `src/gridsim/`, namespace `imhotep::gridsim`, library `imhotep_gridsim`; its Lua side is `imhotep_gridsim_lua`. It is optional (`-DIMHOTEP_BUILD_GRIDSIM=OFF` leaves it out), uses no other part of the engine and draws nothing. A program can have any number of `GridSim`s.

## In a game

A Lua file says what machines there are:

```lua
-- machines.lua
return {
    items = { "stone", "brick" },
    recipes = {
        { name = "brick", takes = { stone = 2 }, gives = { brick = 1 }, seconds = 1.5 },
    },
    pieces = {
        { name = "belt", kind = "belt", speed = 6 },
        { name = "miner", kind = "miner", size = { 2, 2 }, seconds = 1, outlet = { 0, -1 } },
        { name = "chest", kind = "chest", capacity = 50 },
        { name = "kiln", kind = "maker", size = { 2, 2 }, recipes = { "brick" } },
        { name = "arm", kind = "arm", seconds = 0.8 },
    },
}
```

A script makes a grid of them and moves it on:

```lua
function Machines:ready()
    self.grid = GridSim.new(dofile(RES_PATH .. "games/mine/machines.lua"), 200, 200)
    self.grid:SetDeposit(4, 11, "stone", 5000)
    self.grid:Place("miner", 4, 10)
    self.grid:Place("belt", 4, 9, "east")
end

function Machines:process()
    self.grid:Step() -- one sixtieth of a second, however many machines there are
end
```

### Machine files

Every piece has a `name` and a `kind`. A field that isn't listed here is an error, so a spelling mistake can't hide. What the game itself wants to know about a piece or a recipe goes in a table called `game`, which the engine ignores.

A recipe has a `name`, the items it `takes` and `gives` with their numbers, and the `seconds` it needs. With `takes = {}` it makes something from nothing, like a well.

| Kind | Fields |
|---|---|
| `belt` | `speed`: items a second when full. A whole number that divides 60 |
| `miner` | `seconds` for one item. `outlet`: the tile beside it that gets the items, as `{x, y}` from its north-west tile. `size` in tiles, `{1, 1}` if left out |
| `chest` | `capacity` in items. `size` |
| `maker` | `recipes`: names of those it can do. `holds`: it takes in items for this many runs, and stops when that many are waiting to be taken out; 2 if left out. `size` |
| `arm` | `seconds` to bring one item over and come back |

Sizes and outlets are for a piece that faces north. Placing it with another turn turns them too.

### `GridSim` in scripts

`x`, `y` is a tile, from 0. Turns are `"north"`, `"east"`, `"south"` and `"west"`; north if left out. Wrong arguments are Lua errors that say what is wrong.

| Call | Does |
|---|---|
| `GridSim.new(machines, width, height)` | `machines` is the table from a file, or a list of them |
| `grid:Step()` | One step |
| `grid:Place(name, x, y, turn)`, `grid:Turn(x, y, turn)`, `grid:Remove(x, y)` | Give `true` and the items that came off, as `{ stone = 3 }`; or `false` and `"occupied"`, `"off the grid"` or `"empty"` |
| `grid:CanPlace(name, x, y, turn)` | `true`, or `false` and the reason |
| `grid:At(x, y)` | `{ name, x, y, turn }` of the piece there, or nil |
| `grid:SetDeposit(x, y, item, amount)`, `grid:GetDeposit(x, y)` | What a miner on the tile digs up. Endless without an amount; nothing without an item |
| `grid:Contents(x, y)`, `grid:PutIn(x, y, item, count)`, `grid:TakeOut(x, y, item, count)` | The items in a chest or a maker, or in an arm's hand. The last two give how many went in or came out, and do nothing for an arm. A maker takes in only what its recipe needs |
| `grid:RoomFor(x, y, item)`, `grid:Offers(x, y, item)` | How many of an item `PutIn` would take, and how many an arm could take out: of all that is in a chest, but from a maker only what it made |
| `grid:SetRecipe(x, y, recipe)` | What a maker makes; nothing without a name. Answers like `Place`, with what was inside for the recipe before, or `false` and `"empty"` or `"not its recipe"` |
| `grid:GetMaker(x, y)` | `"no recipe"`, `"making"`, `"waiting"` for items or `"full"`; how far it is, from 0 to 1; and its recipe or nil |
| `grid:GetArm(x, y)` | `"waiting"`, `"bringing"`, `"blocked"` or `"returning"`; where its hand is, from 0 over the tile it takes from to 1; and the item in it or nil |
| `grid:GetMiner(x, y)` | `"mining"`, `"blocked"` or `"empty"`, and how far it is with its item, from 0 to 1 |
| `grid:GetBelt(x, y)` | `"stopped"` while there are items on the belt's tile and none of them can move, or else `"running"`. For drawing: a moving belt stands still where its items do. An empty belt runs |
| `grid:ItemsIn(x, y, toX, toY)` | List of `{ x, y, item }` for the items on belts in that rectangle. For small views: a table for each item is slow for thousands |
| `grid:GetSize()` | Width and height |
| `grid:SizeOf(name, turn)`, `grid:KindOf(name)`, `grid:OutletOf(name, x, y, turn)` | What a piece would cover there; its kind, such as `"belt"`; and the tile a miner would give to |
| `grid:Save()`, `GridSim.load(machines, saved)` | A string with the whole state, and a grid made from it. `load` gives nil and the reason if the string is damaged or a machine it needs is gone |

## What a piece does

| Kind | Does |
|---|---|
| `Belt` | Carries items the way it faces, four to a tile, and hands them to the belt, chest or maker in front of it |
| `Miner` | Every `mineSteps`, takes one item from the deposits under it to the tile at its `outlet` |
| `Chest` | Holds up to `capacity` items |
| `Maker` | Turns items into others, as its recipe says. It gives nothing away by itself: arms take out what it made |
| `Arm` | Takes one item at a time from the belt, chest or maker behind it to the one in front of it |

- A belt that only one other belt enters, from a side, is a curve. With two or more, those from the sides join in the middle of the tile, wherever there is room. Two that join at the same tile take turns.
- A belt gives its item only when the next place has room. A full chest stops the belt, then the miners.
- A maker uses up its items when it is done, not when it starts. Taking them out before that stops it, and removing it gives everything back.
- A maker with only one recipe starts with it. Any other does nothing until `SetRecipe`.
- An arm for a maker takes only what that maker needs right now, so one belt can carry everything that its recipe takes. From a maker it takes only what was made, and from a belt the item that is furthest along on its tile.
- Recipes are written with items in any order, and kept in the order of the `items` list.
- x grows to the east, y to the south. A bigger piece takes the tiles to the east and south of the one it is placed on.
- In C++, belt speed is in units per step, 240 units to a tile. It must divide 60, the room one item takes, so that a full belt moves without gaps. Steps are sixtieths of a second, so 6 units a step is also 6 items a second.

## Walking and building

**Walkers.** A `GridWalker` is a square figure that walks freely over the tiles. Machines and the edge of the grid stop it, and it slides along them; it walks over belts. It isn't part of the grid: make as many as there are figures, player or not, and save where they are.

| Call | Does |
|---|---|
| `GridWalker.new(x, y, size)` | Middle and size in tiles |
| `walker:Walk(grid, wayX, wayY, speed)` | One step towards a direction, at `speed` tiles a second. True if it moved |
| `walker:GetPosition()`, `walker:SetPosition(x, y)` | Its middle, in tiles |
| `walker:IsOn(x, y, width, height)` | Is some of it on these tiles? |
| `walker:Reaches(x, y, width, height, reach)` | Is the nearest point of these tiles at most `reach` tiles away? |

**Routes.** A walker that is at most a tile wide can find its own way, around machines and over belts. `GridRoutes` finds the shortest one, and the walker follows it a step at a time.

```lua
local routes = GridRoutes.new(grid)                     -- one for everybody on this grid
local route = routes:Beside(walker, x, y, width, height) -- nil if there is no way
-- each step:
local state, x, y = walker:Follow(grid, route, 3)       -- at 3 tiles a second
```

| Call | Does |
|---|---|
| `GridRoutes.new(grid, limit)` | A search gives up after `limit` tiles, 20,000 if left out. Without a way it has to look at all it can reach |
| `routes:Onto(walker, x, y)` | To that tile |
| `routes:Beside(walker, x, y, width, height)` | To the nearest tile beside these, such as those of a machine |
| `routes:BesideItem(walker, item)` | To the nearest chest or maker that offers the item, by the way there. Also gives its north-west tile |
| `walker:Follow(grid, route, speed)` | One step. `"walking"`, `"there"`, or `"blocked"` when something was built in its way; and where it is now |
| `route:Pack()`, `GridRoute.unpack(text)` | What is left of a route as a short text, for a save |

**The tile under the mouse.** `GameManager.window:GetCursor()` gives the mouse, `GetGroundPoint(cursor.x, cursor.y, height)` the x and z of the ground it is over (nil in the sky), for any camera. `GameManager.window:IsMousePressed(0)` tells if the left button is held. Use the `InputTypes.CLICK` event as well, because a quick click can be over before a tick looks.

**Building.** `res/scripts/grid/GridBuilder.lua` holds the rules of building by hand, without keys or pictures: a piece at the cursor, a turn, a reach, and belts that follow a drag. Its head shows how to use it, and `res/scripts/tests/GridDemo.lua` is a whole example.

## Saving

`GridSim::Save()` gives the whole running state as bytes, and `GridSim::Load()` makes a grid from them that goes on exactly as the saved one would have. In Lua it is a string, which a game can write to a file, with whatever else it wants to keep.

- Types are saved by name. A machine file can change its order and its numbers afterwards; a machine that is on the saved grid must still exist and still fit its place. Recipes can change or go: what a maker no longer takes can be taken out of it.
- Damaged bytes are turned down with a reason. The tests load thousands of damaged saves.
- The file has a format version. When what is saved changes, raise `FormatVersion` in `GridSimSave.cpp` and keep reading the older ones. Version 2 added makers and arms.

## How it stays fast

- **Belts store gaps.** Belts that follow each other make one `BeltLine`. For each item it keeps the room to the one in front, so moving a line changes one number, however many items are on it.
- **What has nothing to do sleeps.** A miner sleeps between two items. A line sleeps when all its items stand still. Whoever waits for room on a belt sleeps until that belt has moved far enough for the next gap to arrive; whoever waits for a chest or maker sleeps until something is taken out. A maker sleeps while it works. An arm sleeps on its way, and beside a belt until the next item it wants can have come by.
- **An edit takes apart only the lines within two tiles of it** and puts them together again.

`imhotep-grid-bench` times it. Milliseconds for one step (median), Release build, one thread of a 2.1 GHz Xeon cloud machine, December 2026. A step has 16.7 ms.

| Lines of 1 miner, 10 belts and 1 chest | Belts | Everything moving | All blocked |
|---:|---:|---:|---:|
| 1,000 | 10,000 | 0.014 | under 0.001 |
| 10,000 | 100,000 | 0.29 | under 0.001 |
| 100,000 | 1,000,000 | 2.9 | 0.003 |

With `--makers`, an arm, a maker and another arm stand before each chest. For 10,000 lines that costs next to nothing on top (0.154 ms in place of 0.151 on the same machine). A long, full belt with many arms costs more: 300 belts of 100 tiles, each with 40 miners and one maker, take 0.07 ms on average and at most 1.2.

## Rules to keep

- **Same start, same edits, same result.** Whole numbers only, and everything is visited in number order. No clock, no random numbers, no order that depends on memory addresses.
- **Belts move first, then items change hands.** Moving a line touches nothing outside it, except to wake who waits for it.
- **Sleeping never changes the result.** A test compares each run with one that wakes everything on every step (`WakeAll`). Saving relies on it: a loaded grid starts with everything awake.

`GridSim::FindMistake()` checks the bookkeeping. The tests run it after each step of 40 runs with random edits, and count every item to see that none is lost.

## Adding a kind of machine

1. Add a `PieceKind`, the numbers it needs to `PieceType`, what makes them valid in `Catalog.cpp`, and its fields to `ReadPiece` in `GridSimLua.cpp`.
2. Give `GridSim` a list for its running state, like `Miner`, and a step for the ones awake. Save and load that list in `GridSimSave.cpp`.
3. Hand items on with `GiveTo`, which also puts the machine to sleep when there is no room. If others can give it items, add it there. If arms can take from it, add it to `FindTakable`, and call `WakeArmsAround` when it has something new.
4. Add it to `RandomRun` in `tests/GridSimTests.cpp`.
