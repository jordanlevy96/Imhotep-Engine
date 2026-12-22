# Rendering and timing

> **Design history / roadmap.** Findings from a code read of `develop` at `d8f5d30` (December 2026). Not built or measured. Source code wins where it differs.

## Target model

Keep one ECS simulation, independent of rendering, with one 3D transform. Treat 2D as a camera and sprite choice on that same core rather than a second engine (the Bevy approach). For large entity counts, run game logic on a fixed, deterministic tick and draw many identical objects in few calls (the Factorio approach).

## Where Imhotep is today

| Area | Today | Files |
|------|-------|-------|
| Transform | One 3D type: `Pos`, `Rotation` (quaternion), `Scale`, plus `Color`. `HierarchySystem` writes `WorldTransform` each frame. | `include/components/Transform.h`, `src/systems/HierarchySystem.cpp` |
| Camera | Perspective only, owned by `Game` (`Game::cam`), not an ECS entity. The only orthographic projection is in `SplashScreen`. | `include/Camera.h`, `src/Camera.cpp` |
| Rendering | One forward path: each `RenderComponent` entity gets its own shader bind and draw call. | `src/systems/RenderSystem.cpp` |
| 2D | No sprites. `Mesh` has no texture coordinates. VaporQube plays on the X/Y plane at `z = 0` with cubes. | `src/util/Mesh.cpp`, `res/games/vaporqube/scripts/` |
| Loop | Lua `process` runs on a fixed 60 Hz tick; tweens, hierarchy and render run once per frame. No physics. | `src/controllers/Game.cpp`, `src/util/FrameTiming.cpp` |

Already in line with the target: simulation is separate from drawing, game logic is on a fixed tick, and VaporQube has a seeded scenario test (`src/games/vaporqube/VaporQubeTests.cpp`).

## Gaps

- **Whole-millisecond delta.** `FrameTiming::Update` uses `duration_cast<milliseconds>`, so each frame drops its fractional time. Expected effect at 60 fps: logic runs a few percent slow and some frames run no tick.
- **No tick cap.** `ShouldUpdateFixedStep` has no maximum steps per frame, so a long stall can snowball.
- **Tweens on frame time.** `TweenSystem::Update` takes the frame delta, outside the fixed tick.
- **Input once per frame.** `ProcessInput` runs before the tick loop, so several ticks in one frame share one input sample.
- **Unused VARIABLE mode.** Nothing calls `Game::SetGameMode` or `SetSimulationSpeed`. If enabled, the `UNCAPPED` branch of `ShouldUpdateSimulation` resets its step counter whenever the clock moves, so it would not stop.
- **Per-draw overhead.** `RenderEntity<RenderComponent>` copies the component (including its uniform map) and rebuilds the view matrix for every entity. No sorting, batching or instancing.

## Suggested order

1. **Orthographic camera** (small). Add a projection mode to `Camera` with `SetOrthographic`, expose it to Lua, and let the editor viewport switch modes.
2. **Timing fixes** (small). Keep fractional milliseconds, cap ticks per frame, move tweens onto the tick (or document them as visual-only), and fix or remove VARIABLE mode.
3. **Sprites** (medium). Load texture coordinates in `Mesh`, add a shared quad mesh and a sprite component (texture, source rect, tint), and draw sprites sorted by depth. Reuse `ResourceManager` and the existing shader path.
4. **Batching** (medium to large, only when counts grow). Compute the view matrix once per frame, stop copying `RenderComponent`, then instance draws per mesh and shader.

## Not checked

- Did not build, run or profile the engine; timing effects are inferred from the code.
- Did not review the `claude/architecture-review-*` branch, the background renderers in depth, or the Python scripting path.
