# Scale and ECS data layout

> **Design history / roadmap.** Findings from a code read of `develop` at `d8f5d30` (December 2026). Not profiled. Source code wins where it differs.

## Intent

Each component type lives in its own tightly packed array, so systems can update many entities by walking memory in order.

## What matches

`SparseSet<T>` in `include/util/SparseSet.h` stores each type in a contiguous `dense` vector, with a `sparse` vector mapping `EntityID` to its dense index and a parallel `entities` vector. Add, lookup and remove are O(1), and remove uses swap-and-pop to keep the array packed.

## Where access drifts from the intent

None of these are bugs; they are per-entity costs that grow with entity count.

- **Copied ID list.** `SparseSet::GetEntities()` returns `entities` by value, so every system copies the full ID list each frame.
- **Checked lookups inside loops.** Systems iterate IDs and call `Registry::GetComponent<T>(id)`, which checks liveness and membership (and may throw) before `dense[sparse[id]]`. Inside a loop over that same set, the checks cannot fail. Example: `TweenSystem::Update` in `src/systems/TweenSystem.cpp`.
- **Heavy, copied components.** `RenderComponent` holds `shared_ptr`s and an `unordered_map` of uniforms (no longer copied per draw). `TweenSystem::Update` copies each `Tween` (including its `std::function`) to read `isActive`. `HierarchyComponent` owns a heap `std::vector` of children.
- **Fixed component set.** The seven `SparseSet` members and `GetComponentSet<T>` specializations (`src/controllers/Registry.cpp`) are hard-coded, so a game cannot add a component type without editing `Registry`.
- **IDs never reused.** `RegisterEntity` only increments, so `sparse` arrays grow to the largest ID ever issued. `GetEntityCount` and `GetEntityByName` scan every entity.
- **Full transform pass.** `HierarchySystem::Update` recomputes every world matrix every frame, recursively, with no dirty flag.
- **Per-entity Lua.** `ScriptSystem::Update` looks up `process` by name on each entity's Lua table every tick.

## Suggested changes

1. **Direct iteration** (done). `Registry::ForEach<T>` walks the dense array with no copies or checked lookups; `DestroyEntity` marks the entity dead at once and removes components when the loop ends. The script, tween, hierarchy and render passes use it. At 50k entities: tweens 34% faster, hierarchy 17%, scripts unchanged (Lua call cost dominates), whole tick 11%.
2. **Plain-data components** (medium). Replace per-entity uniform maps and `std::function` callbacks with small handles or enums, and recompute world transforms only when they change.
3. **Reusable IDs and registered component types** (medium). Recycle entity IDs with a generation counter, and look up component sets through a type-indexed table instead of fixed members.

## Other scale ideas

Lessons from large simulation games (Factorio, Satisfactory), not yet checked against measurements here.

- **Measure first.** Done: see [Baseline](#baseline).
- **Sleeping entities.** Give the ECS an active flag or active set so systems skip idle entities. Done for machines, outside the ECS: see [Grid simulation](../architecture/GRID_SIMULATION.md).
- **Hot loops in C++.** Calling Lua `process` per entity per tick will be the first limit. Move bulk updates into C++ systems over packed arrays, with Lua setting rules and reacting to events. The grid simulation works that way.
- **Batching.** Done, see [With rendering](#with-rendering) and [Rendering and timing](RENDERING_AND_TIMING.md).

## Baseline

`imhotep-stress-bench` (MCP: `run_stress_benchmark`, see [MCP server](../guides/MCP_SERVER.md)) builds a seeded scene headless: one root per four children, 20% of entities with a Lua `process()`, 50% with an active tween. Mean ms per 60 Hz tick over 600 ticks, Release build on a 4-core Linux cloud container, December 2026, before the dense ECS loops (#36). ECS only; drawing is in the next table.

| Entities | Script (20%) | Tween (50%) | Hierarchy | Tick mean | Tick p95 |
|---------:|------:|------:|------:|------:|------:|
| 1,000 | 0.06 | 0.01 | 0.05 | 0.12 | 0.20 |
| 5,000 | 0.26 | 0.06 | 0.23 | 0.56 | 0.60 |
| 10,000 | 0.60 | 0.14 | 0.50 | 1.24 | 1.51 |
| 50,000 | 2.80 | 0.70 | 2.49 | 6.00 | 6.59 |

Costs grow linearly with entity count. Extrapolating, these CPU systems alone would fill a 16.7 ms tick at roughly 130,000 entities in this mix. Rerun after ECS changes and compare.

### With rendering

`imhotep-stress-bench --render` also draws every entity as a lit cube through `RenderSystem` each tick (one draw call each, 1280x720, vsync off). `RenderSystem` is the CPU time to issue the draw calls; `GPU wait` is `glFinish` afterwards. Same container, software OpenGL (Mesa llvmpipe under Xvfb), develop after #36, mean ms per tick.

| Entities | ECS systems | RenderSystem | GPU wait | Tick mean | Tick p95 |
|---------:|------:|------:|------:|------:|------:|
| 1,000 | 0.11 | 6.4 | 0.5 | 7.0 | 7.6 |
| 10,000 | 1.07 | 91 | 0.3 | 93 | 106 |
| 50,000 | 4.86 | 347 | 0.5 | 352 | 376 |

Drawing is the limit, not the ECS: about 9 µs per entity here, so a 60 Hz tick holds roughly 1,700 cubes. The cost is per draw call, not per pixel (a 64x64 window costs the same), so drawing identical meshes together is the lever (done, see below). Software GL does its drawing inside the draw calls, which is why `GPU wait` is near zero; on a real GPU (the Mac) expect much lower `RenderSystem` numbers and a real `GPU wait`. Compare only runs with the same `render.gl_renderer` in the JSON.

Drawing alike objects in one call did this to the whole tick (median ms, same kind of machine, before | after):

| Entities | No shadows | With shadows (`--shadows`) |
|---------:|------:|------:|
| 1,000 | 6.2 \| 4.0 | 22 \| 7.9 |
| 5,000 | 27 \| 19 | 72 \| 33 |

A light of its own for every entity costs the same as one for all: it is part of each object's data.

What is left is mostly the software renderer's own work per vertex, which a graphics card does much faster.
