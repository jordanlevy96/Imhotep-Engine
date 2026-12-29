# Runtime API and scene contracts

C++ headers and binding registration are authoritative.

## Configuration contract

The game loads `IMHOTEP_GAME_CONFIG` (CMake, default `games/vaporqube/conf/settings.yaml` under `res/`) unless `--config <path>` is given. `ConfigLoader` reads the `window`, `game`, and optional `python` and `audio` sections; `EngineCore` then replaces the resource and log directories with `PathResolver` results for development or installed mode. VaporQube's `input:` block and `game.debug` field are not parsed and have no effect.

Paths inside game settings and scene YAML are resource-relative unless an API explicitly says otherwise.

## Scene YAML

VaporQube’s `res/games/vaporqube/scenes/Scene.yaml` is the canonical example:

```yaml
name: "VaporQubeScene"
capabilities:
  ui: true
  input: true
scripts:
  - "games/vaporqube/scripts/GameConstants.lua"
  - "games/vaporqube/scripts/GameLogic.lua"
scene:
  objects:
    - name: "GameGrid"
      components:
        - type: "LuaScript"
          script: "games/vaporqube/scripts/GameGrid.lua"
```

When the editor or MCP tools open a scene (`SceneDocument`), an object's `components` may be omitted or empty; otherwise it must be a list of maps, each with a scalar `type`, or the open fails.

### Light and color

An optional `environment` block sets the light every lit object gets (`Lighting.shader`, `OutlinedCube.shader`), in the game and in the editor. Every field is optional; these are VaporQube's values:

```yaml
environment:
  sun:
    direction: { x: 0.75, y: -0.35, z: -0.55 }  # the way the light travels
    color: { r: 1.0, g: 0.62, b: 0.45 }
    intensity: 0.35
    shadows: 1.0                                # how much of the sun a shadow takes away, 0 (none) to 1
  ambient:                                      # light on the sides no lamp reaches
    sky: { r: 0.35, g: 0.50, b: 0.70 }          # on surfaces facing up
    ground: { r: 0.60, g: 0.25, b: 0.55 }       # on surfaces facing down
  exposure: 0.65                                # brightness of all lit objects
```

`glow` in the same block makes bright parts of the scene bleed light, like neon. It is off without the block:

```yaml
environment:
  glow:
    strength: 1.0     # how much light is added, 0 for none
    threshold: 0.9    # brightness on screen where glowing starts, 0 to 1
    size: 0.1         # how far the light reaches, as a share of the picture's height
```

- Brightness is the strongest of red, green and blue, so pure magenta or cyan counts as fully bright.
- Glow works on the finished picture, so it can't tell objects apart: a bright sky glows too, and a dark block never does. The UI is drawn later and doesn't glow.
- `./imhotep --glow 2` tries a strength on any scene without editing it.

- Without a `sun` there is none, and ambient light is a soft gray. An unknown field or a wrong value fails the load and is reported by the [scene check](TESTING.md#scene-checks-and-play-runs) with its line.
- The light a `Lighting` component names adds to the sun. An object with a lit shader in a `RenderComponent` gets only the sun and ambient light.
- Colors are written as they should look on screen. The shaders add light in linear values and compress highlights so bright colors keep their hue. The sky, the ground grid, `Basic.shader` objects and the UI are not changed by light or exposure.

**Shadows** come with the sun. Solid objects with a lit shader cast and receive them. See-through objects (alpha below 1) only receive them, and `Basic.shader` objects, such as light markers, do neither. The light a `Lighting` component names casts none.

- The tiled ground can catch shadows too: `sunShadowStrength` in `BackgroundTiles.Configure`, 0 to 1. `TiledBackground.lua` uses 0.6, and the editor has a slider for it under **Shadows**.
- `window: { shadowMapSize: 2048 }` in the game config sets the detail (the default), or 0 turns shadows off.
- One map covers everything the camera sees, so shadows get softer, and can stand slightly off their objects, when that is hundreds of units wide.
- A new shader gets shadows with `#include "include/SunShadow.glsl"` and `SunReaching(worldPos, normal)`. Code that draws outside `RenderSystem` also calls `RenderSystem::SetShadowUniforms`.

Smooth edges are a window setting in the game config: `window: { antiAliasing: 4 }` samples per pixel (the default), or 0 for none.

To look at it all, from `build/`: `./imhotep --config ../res/conf/graphics_demo.yaml`.

`strict: true` makes duplicate-role and missing-dependency validation fatal. Capability failures and script load/execution failures are always fatal. Contract-extraction warnings such as an unknown custom role are logged but are not promoted by strict mode.

### Terrain

`TiledBackground.lua` holds the settings of the tiled ground and its mountains, each with a comment. `terrain` picks a look from its `terrains` table, whose settings replace the others:

| | |
|---|---|
| `folds` (default) | Long folds that run away from the camera. VaporQube's look, pinned by `engine.terrain-height` |
| `peaks` | Separate peaks and passes; near mountains hide the ones behind them |
| `mine` | The look saved with the sliders, once there is one |

- A scene picks one with `terrain: "peaks"` under its `TiledBackground` script. Other settings the scene gives, such as `mountainHeight: 320`, win over the look. Lua picks one with `TiledBackground:setTerrain("peaks")`. To add a look, add its settings to `terrains`.
- `mountainOcclusion` is what hides the far mountains. It is off for `folds`, because it changes their look a little.
- `mountainSource` is the noise the heights are made of, `"folds"` or `"peaks"`.
- A new source, such as a height map image, is a function from world X and Z to a height between 0 and 1 (`TerrainHeights` in `TerrainHeight.h`). The valley, height tiles and drawing work on any source.

**Sliders.** From `build/`: `./imhotep --config ../res/conf/terrain_demo.yaml` shows the ground from VaporQube's camera, with a button per look and a slider for each of eight settings. Moving one changes nothing on disk. **Save as mine** writes `res/scripts/backgrounds/TerrainMine.lua`, which a game uses only when its scene says `terrain: "mine"`. Its sliders are the mountain settings in `TiledBackground.lua`'s `controls` list, which the [editor](EDITOR.md#script-settings) shows too, and saves in the scene.

`BackgroundTiles.Configure` can be called every frame. It rebuilds only what changed: most settings go straight to the shader, those that shape the mountains refill the height tiles in view, and tile sizes and counts rebuild all tiles.

### Script settings

Every other field of a `LuaScript` component goes to the script before its `ready()`:

```yaml
- type: "LuaScript"
  script: "scripts/backgrounds/SkyBackground.lua"
  sunRadius: 0.2
  sunPos.y: 0.75      # field y of the script's table sunPos
```

A field that is a number or a boolean in the script stays one. Anything else arrives as text. `self.__sceneFields` names the fields the scene set.

**Settings in the editor.** A script lists what the editor should offer in `controls`. A new slider is one line, with no engine or editor code:

```lua
SkyBackground = {
    editorPreview = true,
    controls = {
        { group = "Sun", key = "sunRadius", label = "Sun size", min = 0, max = 0.5, digits = 2, hint = "Shown below the slider." },
        { group = "Colors", key = "topColor", label = "Top of the sky", color = true },
    },
    sunRadius = 0.12,
    topColor = { r = 0.12, g = 0.65, b = 0.90 },
```

| Line has | Shown as |
|---|---|
| `min`, `max`, `digits` (default 2) | A slider. A typed number may go past its ends |
| `color = true` | Three sliders, for `key.r`, `key.g` and `key.b` |
| `options = { "a", { value = 1, label = "One" } }` | A button each |
| `files = "models/*.obj"` | Text: existing files in that resource folder, with commas between them |
| none of these | Text |

- `key` is the field. `label`, `hint` and `group` are optional. Each group is a button above the settings.
- The editor runs the file by itself, with only Lua's basic functions, to read the list. A script that needs its game to load (as `GameGrid.lua` does) has no settings in the editor.
- `editorPreview = true` lets the editor call `ready()` too, with all engine functions, when the scene opens and after each change. Use it only when `ready()` does nothing but tell a renderer what to draw.
- If the values in use come from more than the script's own fields, a `settings()` method can return them, as `TiledBackground.lua` does for its looks.

`editorCamera: { x: 9, y: 19, z: 54.1 }` at the top level of a scene is where the editor looks from. The game ignores it.

## Lua scene-module contract

A scene script may return a module table with `_contract`:

```lua
return {
    _contract = {
        role = "game",
        requires = {"constants", "data"},
        needs = {"ui", "input"}
    },
    init = function(self, ctx)
        self.constants = ctx.constants
    end
}
```

- `role` identifies a provider in the scene context. Known roles include `game`, `constants`, `data`, `input`, `grid`, `entity`, and `music`; custom roles are supported.
- `requires` names roles that must be initialized first. `SceneLoader` topologically sorts these dependencies and rejects cycles.
- `needs` names engine capabilities declared by the scene.
- `init(ctx)` is optional and runs after validation in dependency order.
- Scripts without `_contract` remain supported as legacy modules and do not warn merely for omitting the contract. Nil/non-table returns, added globals, and other contract issues can log warnings.
- A script load or execution failure makes scene loading fail.

Resolved modules are exposed through `SceneModules` and the scene context.

## Generic Lua UI bindings

- `SetUIValue(path, value)` — writes an `int`, `double`, `string`, or `bool` into the bound `LuaUIState`; a changed value marks it dirty.
- `RefreshUI()` — re-evaluates the template if dirty and queues the HTML for rendering (identical HTML is skipped).

See [Reactive HTML UI](UI_SYSTEM.md) for scheduling and event behavior.

## Audio

Scripts use the global `Audio` table, or `ctx.audio` in a scene that declares `audio: true`. Paths are relative to `res/`. WAV, FLAC and MP3 play; for music that loops without a gap, use WAV or FLAC.

```lua
Audio.PlayMusic("games/vaporqube/audio/music/theme.wav")  -- streamed and looped; false if it can't play
Audio.PauseMusic()                                        -- also ResumeMusic(), StopMusic(), IsMusicPlaying()
Audio.PlaySFX("games/vaporqube/audio/sfx/click.wav")      -- plays once, over anything else
Audio.SetMusicVolume(0.5)                                 -- also SetMasterVolume, SetSFXVolume, SetMuted(true); each has a getter
Audio.ListFiles("games/vaporqube/audio/music/")           -- names of the files that can play
```

- Starting volumes come from the game config's `audio` block: `masterVolume`, `musicVolume`, `sfxVolume` (0 to 1) and `muted`.
- Music keeps playing while `GameManager` is paused. A game that wants silence calls `PauseMusic`, as VaporQube's `GameLogic.lua` does.
- Without a sound device the game runs silently. The editor has no audio. Test, capture and `--play` runs send sound nowhere and play it in step with the ticks.

VaporQube loops the first file (by name) in `res/games/vaporqube/audio/music/`. Git ignores that folder's files; use `git add -f` to commit a track.

## Generic entity bindings

The Lua VM exposes entity/component helpers including `RegisterEntity`, `DestroyEntity`, `AddChild`, `GetParent`, `RemoveChild`, transform access, and specialized component setters registered in `ScriptManager::RegisterFunctions`.

The C++ registry API uses stable `EntityID` values and sparse component sets:

```cpp
Registry &registry = Registry::GetInstance();
EntityID entity = registry.RegisterEntity("Example");
Transform transform;
registry.RegisterComponent<Transform>(entity, transform);
```

Always check liveness when retaining IDs across destruction. Duplicate registration upserts the component for the live entity.

## Frame contract

Each frame (`Game::StepFrame`, `Game::Render`, `Game::EndFrame`) processes input and scripts, updates tweens, computes world transforms, renders the world, composites the HTML UI, and polls/swaps through `EngineCore`. `HierarchySystem::Update` must precede render consumers because `RenderSystem` reads `WorldTransform` rather than rebuilding parent transforms itself.

### Pause and game speed

Game time is real time multiplied by the current speed. A faster speed runs more script ticks per frame, each the same length as at normal speed, so game logic needs no changes.

```lua
GameManager:SetSimulationSpeed(SimulationSpeed.FAST)  -- PAUSED, SLOW 0.5x, NORMAL, FAST 2x, FASTER 3x, FASTEST 5x, UNCAPPED
GameManager:TogglePause()                             -- also Pause(), Resume() and IsPaused()
GameManager:GetSimulationMultiplier()                 -- 2.0 at FAST, 0.0 while paused
```

`Resume` goes back to the speed before the pause. Setting any speed also ends a pause.

| While paused | |
|---|---|
| Stops | Script `process`, tweens, the sky background |
| Keeps running | `HandleInput`, UI events and `RefreshUI`, the camera, world transforms, drawing |

- `process(delta)` always gets one tick's length. `GameManager.delta` is the frame's real time in ms, for things that should not follow the game's speed, such as the camera.
- A pause made in `process` takes effect once that tick and its tweens are done.
- One frame adds at most 250 ms of game time (`FrameTiming::MaxGameDelta`), so a stall is not caught up afterwards and a tick rate the computer can't keep up with slows the game down instead of freezing it.

To try it, from `build/`: `./imhotep --config ../res/conf/clock_demo.yaml`.

## Contract boundaries

- C++ owns platform integration, rendering, ECS storage, resource lifetime, and bindings.
- Lua owns game modules, gameplay state/transitions, and UI-facing game methods.
- HTML/CSS/Lua UI state owns presentation structure and bindings.
- Python is optional analytics/extension support; it is not required for VaporQube gameplay.

For implementation symbols, start with `EngineCore`, `Registry`, `ScriptManager`, `SceneLoader`, `SceneModule`, `SceneContext`, and the current architecture guide.
