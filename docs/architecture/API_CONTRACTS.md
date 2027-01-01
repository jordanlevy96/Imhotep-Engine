# Runtime API and scene contracts

C++ headers and binding registration are authoritative.

## Configuration contract

The game loads `IMHOTEP_GAME_CONFIG` (CMake, default `games/vaporqube/conf/settings.yaml` under `res/`) unless `--config <path>` is given. `ConfigLoader` reads the `window`, `game`, and optional `python` sections; `EngineCore` then replaces the resource and log directories with `PathResolver` results for development or installed mode. VaporQube's `input:` block and `game.debug` field are not parsed and have no effect.

Paths inside game settings and scene YAML are resource-relative unless an API explicitly says otherwise.

### Where files are looked up

A game is in `res/games/<name>/`, or in a folder of its own anywhere on disk (`--game <folder>`, [how to make one](../guides/WORKFLOWS.md#make-a-game-in-its-own-folder)). `ResourceFolders` looks files up:

1. In the game's own folder, if it has one.
2. In the engine's `res/`.

So `shader: "Lighting.shader"` is the game's `shaders/Lighting.shader` if there is one, and the engine's otherwise. This goes for scenes, scripts, shaders, effects and their presets, models and the UI files a config names. In detail:

- **Shader includes**: a file that isn't beside the shader comes from the same place in the engine's `shaders/`, so a game's shader can use `include/Object.glsl`.
- **In Lua**: `GameManager.conf:findResource("scripts/Levels.lua")` is the path of a file, looked up the same way. `GameManager.conf.gamePath` is the game's folder, or `""` for a game in `res/`. `GameManager.conf.resPath` is always the engine's `res/`.
- **Python** modules come from the game's `scripts/`, then the engine's.
- **What the engine draws and runs itself** (the sky, ground and glow shaders, `scripts/init.lua`, the editor's page) always comes from `res/`.
- **Logs** go to the engine's `logs/`, not into the game's folder. The terrain sliders' **Save as mine** writes `conf/TerrainMine.lua` in the game's folder.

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

An object's optional `transform` says where it is. Every group and every value in one is optional:

```yaml
transform:
  pos: { x: 0, y: 2, z: 0 }
  rotation: { x: 0, y: 45, z: 0 }        # degrees
  scale: { x: 1, y: 1, z: 1 }
  color: { r: 1.0, g: 0.5, b: 0.2, a: 1.0 }
```

`rotation` turns the object around the world's X axis first, then Y, then Z. A positive angle turns counterclockwise for someone the axis points at. The game and the editor both read the block with `SceneTransform::Read`.

### Camera

An optional `camera` block says where the game looks from when the scene starts. The editor opens the scene there too. Every field is optional:

```yaml
camera:
  position: { x: 0, y: 24, z: 16 }
  yaw: 90            # degrees: 90 looks along -Z, 0 along -X
  pitch: -56         # degrees: below 0 looks down
  viewHeight: 22     # no perspective: this many world units from the bottom of the picture to its top
  fov: 45            # or perspective, with this field of view in degrees (the default)
```

- **Without perspective** (`viewHeight` above 0) an object is equally large wherever it is, as in games drawn from a fixed angle. Zooming is changing `viewHeight`; moving the camera closer changes nothing.
- Scripts move the camera from `ready()` on, with or without the block: `GameManager.camera:SetOrthographic(viewHeight)`, `SetPerspective(fov)`, `SetYawPitch(yaw, pitch)` and `transform.Pos`. The other of the two projections ends when one is set.
- `editorCamera` (below) wins over it in the editor.
- The tiled ground is made for a camera with perspective near the ground.
- To see it, from `build/`: `./imhotep --config ../res/conf/graphics_demo.yaml --scene scenes/tests/FlatView.yaml`.

### Light and color

An optional `environment` block sets the light every lit object gets (`Lighting.shader`, `OutlinedCube.shader`), in the game and in the editor. Every field is optional; these are VaporQube's values:

```yaml
environment:
  sun:
    direction: { x: 0, y: -0.35, z: 0.94 }      # the way the light travels
    color: { r: 1.0, g: 0.62, b: 0.45 }
    intensity: 1.5
    shadows: 1.0                                # how much of the sun a shadow takes away, 0 (none) to 1
    followSky: true                             # shine from the sun the sky shows, instead of along direction
    raise: 15.7                                 # degrees to lift the light above that sun
  ambient:                                      # light on the sides no lamp reaches
    sky: { r: 0.85, g: 0.76, b: 0.92 }          # on surfaces facing up
    ground: { r: 0.88, g: 0.62, b: 0.86 }       # on surfaces facing down
  exposure: 0.65                                # brightness of all lit objects
```

- Without a `sun` there is none, and ambient light is a soft gray. An unknown field or a wrong value fails the load and is reported by the [scene check](TESTING.md#scene-checks-and-play-runs) with its line.
- The light a `Lighting` component names adds to the sun. An object with a lit shader in a `RenderComponent` gets only the sun and ambient light.
- Colors are written as they should look on screen. The shaders add light in linear values and compress highlights so bright colors keep their hue. The sky, the ground grid, `Basic.shader` objects and the UI are not changed by light or exposure.

**Following the sky.** With `followSky: true` the light comes from the sun that the scene's sky script draws, so moving that sun moves light and shadows.

- `SkyBackground.lua` says where its sun is. Any other script that draws one does it with the Lua table `SkySun`, once or every tick:

| | |
|---|---|
| `SkySun.SetOnScreen(x, y)` | For a sky that stays put on the screen: 0, 0 is bottom left, 1, 1 top right. In the editor it stays put in the scene |
| `SkySun.SetDirection(x, y, z)` | For a sky that turns with the world: from the scene to the sun |
| `SkySun.Clear()` | The sky shows no sun |

- `raise` is for skies whose sun is low because it looks good there. Such a light would reach little but edges, as in VaporQube, whose sun is 5 degrees up.
- Without a sun in the sky, `direction` counts.
- Only the direction follows. Color and intensity stay the scene's, and so do lamps.

**Shadows** come with the sun. Solid objects with a lit shader cast and receive them. See-through objects (alpha below 1) only receive them, and `Basic.shader` objects, such as light markers, do neither. The light a `Lighting` component names casts none.

- The tiled ground can catch shadows too: `sunShadowStrength` in `BackgroundTiles.Configure`, 0 to 1. `TiledBackground.lua` uses 0.6, and the editor has a slider for it under **Shadows**.
- `window: { shadowMapSize: 2048 }` in the game config sets the detail (the default), or 0 turns shadows off.
- One map covers everything the camera sees, so shadows get softer, and can stand slightly off their objects, when that is hundreds of units wide.
- A new shader gets shadows with `#include "include/SunShadow.glsl"` and `SunReaching(worldPos, normal)`. Code that draws outside `RenderSystem` also calls `RenderSystem::SetShadowUniforms`.

Smooth edges are a window setting in the game config: `window: { antiAliasing: 4 }` samples per pixel (the default), or 0 for none.

To look at it all, from `build/`: `./imhotep --config ../res/conf/graphics_demo.yaml`.

## Shaders for scene objects

`RenderSystem` draws objects with the same mesh and shader in one call. So what differs between them reaches the shader per object, not as uniforms.

- **Vertex section**: `#include "include/Object.glsl"` gives `model`, `normalMatrix`, `color`, `lampColor` and `lampPos`. Call `PassObjectData()` in `main()`. It uses input locations 4 to 13; 0 and 1 are the mesh's position and normal.
- **Fragment section**: `flat in vec4 objectColor;`. `include/Lighting.glsl` reads the light.
- **Uniforms**, the same for a whole call: `view`, `projection`, `viewPos`, and those of the `include/` files.
- **Order**: solid objects first, then see-through ones (alpha below 1) in the order they were made. A see-through object doesn't show another see-through one behind it that was made later.
- `RenderComponent::AddUniform` from C++ still works, but each such object takes a call of its own.
- **Older shaders**, with `uniform mat4 model` or `uniform vec4 objectColor` of their own, can't draw their objects, which show in bright pink instead. The log names each one and says what to change, and so does the editor's **Mesh** tab when one of its objects is selected.

`strict: true` makes duplicate-role and missing-dependency validation fatal. Capability failures and script load/execution failures are always fatal. Contract-extraction warnings such as an unknown custom role are logged but are not promoted by strict mode.

### Pictures in the scene

A `Sprite` component shows a picture file at an object's place, for games drawn in 2D or from a fixed angle. Only `picture` is needed:

```yaml
- name: "Figure"
  transform:
    pos: { x: 2, y: 0, z: -1 }
  components:
    - type: "Sprite"
      picture: "textures/figure.png"   # .png or .jpg in the resource folder
      columns: 4                       # the file is a sheet of equal frames: 4 side by side,
      rows: 3                          # 3 below each other. They count from 0, row by row from the top
      frame: 8                         # the first frame to play
      frames: 4                        # how many; 1 (the default) stands still
      fps: 8
```

| Field | Default | |
|---|---|---|
| `loop` | true | false stops at the last frame |
| `pixelsPerUnit` | 64 | So many pixels are one unit in the world, times the object's scale. Use one value for a whole game, and pictures fit together |
| `facing` | camera | `camera` stands upright and always faces the camera. `ground` lies flat and turns with the object's `rotation`, for floors and paths |
| `pivotX`, `pivotY` | 0.5, 0 | The spot of a frame that is at the object's position, from 0 left or bottom to 1. For `ground` it is the middle, 0.5 and 0.5 |
| `shadow` | 0 | How dark the shadow of a standing picture is, to 1. See below |
| `flip` | false | Mirrors left and right |
| `layer` | 0 | A higher layer covers a lower one, wherever they are |
| `smooth` | true | false keeps the pixels of pixel art sharp |

The object's `color` tints the picture, and its `a` makes it see-through.

**What covers what.** By layer, then what lies on the ground before what stands on it, then far before near. What counts is where an object's position is, so put `pivot` where the picture touches the ground. A figure then passes behind a tall tower and in front of a path.

- Solid 3D objects and pictures hide each other by distance too. See-through 3D objects are drawn before all pictures.
- Pictures show the colors they were drawn in; the scene's light changes only their shadows.
- Frames follow game time: they stop in a pause and speed up with the game. All that loop are in step, so the tiles of a moving path fit.

**Shadows.** With `shadow`, the same frame is drawn once more in black, laid on the ground at the object's position. The scene's [sun](#light-and-color) says which way it falls, how long it is and, with `sun.shadows`, how dark. No sun, no shadow.

- It falls on what lies on the ground in its layer and those below, not up a wall or over other standing pictures.
- A sun right beside a picture would make a line of it, so a shadow always keeps some width. A low sun makes it at most 3 times as long as the picture is tall.
- Two shadows on one spot are darker than one. 3D objects cast none on pictures, and pictures none on the sides of 3D objects.

**From Lua:**

```lua
local id = RegisterEntity()
RegisterSprite(id, { picture = "textures/figure.png", columns = 4, rows = 3 })  -- the fields above

local sprite = GetSprite(id)
sprite:Play(8, 4, 8, true)   -- first frame, how many, frames per second, loop; starts now
sprite.flip = true           -- also layer, shadow, and frame for one that stands still
if sprite:IsOver() then ... end
```

**Speed.** Thousands are drawn in few calls: neighbors in the drawing order share one, up to 8 different files in each. So put what a game shows a lot of into few files. `imhotep-stress-bench --render --sprites` times it.

Demo, from `build/`: `./imhotep --config ../res/conf/pictures_demo.yaml`. The build draws its plain shapes (`src/tools/PlaceholderPictures.cpp`), so that the repository holds no made-up artwork.

### Screen effects

A scene can list effects that change its finished 3D picture, in the game and in the editor. Each one gets the picture that the one before it left. The [editor](EDITOR.md#screen-effects) adds, orders and tunes them.

```yaml
effects:
  - effect: Bloom       # res/shaders/effects/Bloom.shader
    strength: 1.6       # settings the scene changes; the others keep the shader's own values
  - effect: Color
    enabled: false      # in the list, but not drawn
    bright.r: 0.8       # one channel of a color
```

| Effect | |
|---|---|
| `Bloom` | Bright parts bleed light, like neon. Brightness is the strongest of red, green and blue. It can't tell objects apart: a bright sky glows too, and a dark block never does |
| `Color` | Brightness, contrast, saturation, hue, and the colors that white and black become |
| `Lens` | Curved glass, zoom, dark corners and color fringes |
| `Lines` | Stripes of any number, angle and color, still or moving |
| `Noise` | Film grain, static or streaks |
| `Pixels` | Big pixels and few colors |
| `Wave` | Ripples, or rows that jump like a worn tape |

The same effect can be in the list more than once.

- The UI is drawn later and has no effects.
- A missing or broken shader is left out of the picture, and an unknown setting is ignored. The editor and the log say why, and the [scene check](TESTING.md#scene-checks-and-play-runs) finds everything but shader errors. A value that isn't a number fails the load.
- `environment.glow`, from before this list, still works as a `Bloom` in front of it. The first change to the effects in the editor turns it into an entry.
- `./imhotep --glow 2` tries a bloom of that strength on any scene.
- Demo, from `build/`: `./imhotep --config ../res/conf/effects_demo.yaml`.

**A preset** is a ready-made list, such as Old TV or Old film: a file in `res/shaders/effects/presets/` with a `name`, a `hint` and `effects` as above. Using one copies its effects into the scene, so changing the preset file later doesn't change scenes. A new preset is one more file.

**A new effect is one shader file** in `res/shaders/effects/`, with no C++. It then shows in the editor's list by its file name, with the text of its first line (`// Name: what it does.`):

```glsl
// Greenish: mixes in the green channel.
#shader vertex
#version 330 core
#include "../include/FullScreen.glsl"

#shader fragment
#version 330 core
in vec2 uv;                 // 0 to 1 across the picture
out vec4 FragColor;
uniform sampler2D picture;  // the picture so far
uniform float time;         // game seconds, only if it moves

uniform float amount = 0.5; // { label = "Amount", min = 0, max = 1, hint = "Shown below the slider." }

void main()
{
    vec3 color = texture(picture, uv).rgb;
    FragColor = vec4(mix(color, color.ggg, amount), 1.0);
}
```

A `uniform` line that ends in braces is a setting. The line gives its key, type and start value, which must be plain numbers. The braces hold the rest of a [`controls` line](#script-settings), with the same fields.

| Type | Shown as |
|---|---|
| `float`, `int` | A slider with `min` and `max`, or buttons with `options` |
| `bool` | Off and On |
| `vec3` | A color, as three sliders |

The format isn't tied to effects (`ShaderSettings.h` reads any shader file), but only effects use it so far. An effect that needs several passes needs C++, as Bloom does (`Glow.cpp`).

### Terrain

`TiledBackground.lua` holds the settings of the tiled ground and its mountains, each with a comment. `terrain` picks a look from its `terrains` table, whose settings replace the others:

| | |
|---|---|
| `folds` (default) | Long folds that run away from the camera. VaporQube's look, pinned by `engine.terrain-height` |
| `peaks` | Separate peaks and passes; near mountains hide the ones behind them |
| `mine` | The look saved with the sliders, once there is one |

- A scene picks one with `terrain: "peaks"` under its `TiledBackground` script. Other settings the scene gives, such as `mountainHeight: 320`, win over the look. Lua picks one with `TiledBackground:setTerrain("peaks")`. To add a look, add its settings to `terrains`.
- `mountainOcclusion` is what hides the far mountains. It is off for `folds`, because it changes their look a little.
- `minorLineColor` and `majorLineColor` color the thin and the thick grid lines; the line at the horizon takes the thick ones' color. The editor has sliders for both under **Colors**.
- `mountainSource` is the noise the heights are made of, `"folds"` or `"peaks"`.
- A new source, such as a height map image, is a function from world X and Z to a height between 0 and 1 (`TerrainHeights` in `TerrainHeight.h`). The valley, height tiles and drawing work on any source.

**Sliders.** From `build/`: `./imhotep --config ../res/conf/terrain_demo.yaml` shows the ground from VaporQube's camera, with a button per look and a slider for each of eight settings. Moving one changes nothing on disk. **Save as mine** writes `res/scripts/backgrounds/TerrainMine.lua` (or `conf/TerrainMine.lua` of a [game with its own folder](#where-files-are-looked-up)), which a game uses only when its scene says `terrain: "mine"`. Its sliders are the mountain settings in `TiledBackground.lua`'s `controls` list, which the [editor](EDITOR.md#script-settings) shows too, and saves in the scene.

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
- The editor runs the file by itself, with only Lua's basic functions, to read the list. A script that needs its game to load has no settings in the editor.
- While the game [plays in the editor](EDITOR.md#values-while-playing), the same settings change the running game. Read a field where you use it, in `process()` for example, and the game follows.
- `editorPreview` shows what the script makes in the editor's scene view; see [Script previews](#script-previews).
- If the values in use come from more than the script's own fields, a `settings()` method can return them, as `TiledBackground.lua` does for its looks.

### Script previews

The game isn't running in the editor, so what a script makes at the start or as it plays shows only if the script says how. The editor calls the preview when the scene opens and again after each change to the object.

| `editorPreview` | The editor calls | Use it when |
|---|---|---|
| `true` | `ready()` | `ready()` makes all there is to see, as in `SkyBackground.lua` |
| a function | that function | There is more to show, such as a game a few moves in |

```lua
editorPreview = function(self)
    self:ready()
    self:setupPlayfield()
end,
```

Call the game's own functions in it, so that the preview can't differ from the game. `GameGrid.lua` plays six pieces; `FlyingProps.lua` runs `process()` for its first 45 seconds.

- **Nothing is saved.** Objects that a preview makes are never in the scene file. The next preview of the same object, or another scene, removes them.
- **It stands still.** The editor calls no `process()` or input functions afterwards.
- **It can't change the rest.** `DestroyEntity` works only on what the preview made, `SetUIValue` and `RefreshUI` do nothing, and globals stay in the script. A preview must not change the scene's own objects through other functions; nothing stops that.
- **Modules work.** If `_contract.requires` is set, the scene's `scripts` are loaded and started for the preview, in `SceneModules` as in the game. Read them in `ready()` rather than at the top of the file.
- **Random numbers repeat**, so the picture is the same each time.
- **An error removes the whole preview** and shows in the object's Settings tab.
- Selecting an object outlines everything its script made, and clicking any of it selects the object.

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

- `role` identifies a provider in the scene context. Known roles include `game`, `constants`, `data`, `input`, `grid`, and `entity`; custom roles are supported.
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

### Window and UI size

For a settings menu, or a key:

```lua
local window, ui = GameManager.window, GameManager.htmlRenderer
window:SetFullscreen(not window:IsFullscreen())
ui:SetPixelRatio(window:GetPixelRatio() * 1.25)  -- a quarter larger than normal, also on a Retina display
```

- Full screen keeps the display's resolution. `SetFullscreen(false)` goes back to the window as it was. Hidden windows, as in play runs, stay as they are.
- `window:GetPixelRatio()` is 2 on a Retina display and can change when the window moves to another one. A game that wants to follow it calls `SetPixelRatio` again; that costs nothing when the number is the same.

## Contract boundaries

- C++ owns platform integration, rendering, ECS storage, resource lifetime, and bindings.
- Lua owns game modules, gameplay state/transitions, and UI-facing game methods.
- HTML/CSS/Lua UI state owns presentation structure and bindings.
- Python is optional analytics/extension support; it is not required for VaporQube gameplay.

For implementation symbols, start with `EngineCore`, `Registry`, `ScriptManager`, `SceneLoader`, `SceneModule`, `SceneContext`, and the current architecture guide.
