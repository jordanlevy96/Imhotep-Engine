# Grid simulation

Belts, miners and chests on a grid of tiles, for games with many machines. The code is in `include/gridsim/` and `src/gridsim/`, namespace `imhotep::gridsim`, library `imhotep_gridsim`. It is optional (`-DIMHOTEP_BUILD_GRIDSIM=OFF` leaves it out), uses no other part of the engine and draws nothing. A program can have any number of `GridSim`s.

```cpp
auto catalog = std::make_shared<Catalog>();      // item and piece types
GridSim sim(catalog, 200, 200);                  // width and height in tiles
sim.SetDeposit({4, 11}, {ore, 5000});            // something to mine
sim.Place(miner, {4, 10}, Direction::North, left);
sim.Place(belt, {4, 9}, Direction::East, left);
sim.Step();                                      // one sixtieth of a second
```

## What a piece does

| Kind | Does |
|---|---|
| `Belt` | Carries items the way it faces, four to a tile, and hands them to the belt or chest in front of it |
| `Miner` | Every `mineSteps`, takes one item from the deposits under it to the tile at its `outlet` |
| `Chest` | Holds up to `capacity` items |

- A belt that only one other belt enters, from a side, is a curve. With two or more, those from the sides join in the middle of the tile, wherever there is room. Two that join at the same tile take turns.
- A belt gives its item only when the next place has room. A full chest stops the belt, then the miners.
- x grows to the east, y to the south. A bigger piece takes the tiles to the east and south of the one it is placed on.
- Belt speed is in units per step, 240 units to a tile. It must divide 60, the room one item takes, so that a full belt moves without gaps: 6 is 6 items a second.

## How it stays fast

- **Belts store gaps.** Belts that follow each other make one `BeltLine`. For each item it keeps the room to the one in front, so moving a line changes one number, however many items are on it.
- **What has nothing to do sleeps.** A miner sleeps between two items. A line sleeps when all its items stand still. Whoever waits for room on a belt sleeps until that belt has moved far enough for the next gap to arrive; whoever waits for a chest sleeps until something is taken out.
- **An edit takes apart only the lines within two tiles of it** and puts them together again.

`imhotep-grid-bench` times it. Milliseconds for one step (median), Release build, one thread of a 2.1 GHz Xeon cloud machine, December 2026. A step has 16.7 ms.

| Lines of 1 miner, 10 belts and 1 chest | Belts | Everything moving | All blocked |
|---:|---:|---:|---:|
| 1,000 | 10,000 | 0.014 | under 0.001 |
| 10,000 | 100,000 | 0.29 | under 0.001 |
| 100,000 | 1,000,000 | 2.9 | 0.003 |

## Rules to keep

- **Same start, same edits, same result.** Whole numbers only, and everything is visited in number order. No clock, no random numbers, no order that depends on memory addresses.
- **Belts move first, then items change hands.** Moving a line touches nothing outside it, except to wake who waits for it.
- **Sleeping never changes the result.** A test compares each run with one that wakes everything on every step (`WakeAll`).

`GridSim::FindMistake()` checks the bookkeeping. The tests run it after each step of 40 runs with random edits, and count every item to see that none is lost.

## Adding a kind of machine

1. Add a `PieceKind`, the numbers it needs to `PieceType`, and what makes them valid in `Catalog.cpp`.
2. Give `GridSim` a list for its running state, like `Miner`, and a step for the ones awake.
3. Hand items on with `GiveTo`, which also puts the machine to sleep when there is no room.
4. Add it to `RandomRun` in `tests/GridSimTests.cpp`.
