# Rendering and timing

> **Design history / roadmap.** Findings from a code read of `develop` at `d8f5d30` (December 2026). Not built or measured. Source code wins where it differs.

## Target model

Keep one ECS simulation, independent of rendering, with one 3D transform. Treat 2D as a camera and sprite choice on that same core rather than a second engine (the Bevy approach). For large entity counts, run game logic on a fixed, deterministic tick and draw many identical objects in few calls (the Factorio approach).

## Where Imhotep is today

| Area | Today | Files |
|------|-------|-------|
| Transform | One 3D type: `Pos`, `Rotation` (quaternion), `Scale`, plus `Color`. `HierarchySystem` writes `WorldTransform` each frame. | `include/components/Transform.h`, `src/systems/HierarchySystem.cpp` |
| Camera | With or without perspective, owned by `Game` (`Game::cam`), not an ECS entity. | `include/Camera.h`, `src/Camera.cpp` |
| Rendering | One forward path. `RenderComponent` entities with the same mesh and shader share a draw call. | `src/systems/RenderSystem.cpp`, `src/systems/DrawPlan.cpp` |
| 2D | `Sprite` components show picture files, sorted by where they stand and drawn in few calls. `Mesh` has no texture coordinates. VaporQube plays on the X/Y plane at `z = 0` with cubes. | `src/systems/SpriteSystem.cpp`, `src/systems/SpritePlan.cpp`, `res/games/vaporqube/scripts/` |
| Loop | Lua `process` runs on a fixed 60 Hz tick; hierarchy and render run once per frame, tweens after each tick and once per frame. No physics. | `src/controllers/Game.cpp`, `src/util/FrameTiming.cpp` |

Already in line with the target: simulation is separate from drawing, game logic is on a fixed tick, and VaporQube has a seeded scenario test (`src/games/vaporqube/VaporQubeTests.cpp`).

## Gaps

- **Input once per frame.** `ProcessInput` runs before the tick loop, so several ticks in one frame share one input sample.
- **Unused VARIABLE mode.** Nothing calls `Game::SetGameMode`. Pause and speed work in the normal loop, so this mode only adds drawing at a separate rate.
- **No culling.** Every object is sent to the graphics card, also those outside the view.

## Suggested order

1. **Orthographic camera** (small). Done: [scene camera](../architecture/API_CONTRACTS.md#camera).
2. **Timing fixes** (small). Done: fractional milliseconds, a limit per frame, pause and speed ([game time](../architecture/API_CONTRACTS.md#pause-and-game-speed)). Left: decide whether VARIABLE mode is worth keeping.
3. **Sprites** (medium). Done: [pictures in the scene](../architecture/API_CONTRACTS.md#pictures-in-the-scene).
4. **Batching** (medium to large). Done: instanced draws per mesh and shader.

## Not checked

- Did not build, run or profile the engine; timing effects are inferred from the code.
- Did not review the `claude/architecture-review-*` branch, the background renderers in depth, or the Python scripting path.
