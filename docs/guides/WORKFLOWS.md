# Development workflows

Build, run, and test commands are in the [README](../../README.md). Always run executables from `build/`: in development `PathResolver::GetResourcePath()` returns `../res/`, so launching from the repository root breaks resource paths.

## Make a game in its own folder

A game can live in any folder, such as a repository of its own, and use the engine from here.

1. Copy `examples/game-folder` to where the game should be.
2. From `build/`, run `./imhotep-editor --game <folder>` to edit it and `./imhotep --game <folder>` to play it.

| In the folder | |
|---|---|
| `conf/settings.yaml` | Required, and what makes it a game's folder. Names the first scene, the three UI files and the window size |
| the scene and UI files it names | Required |
| `tables/` | The game's content, if it keeps that in [data tables](../architecture/DATA_TABLES.md) |
| `scenes/`, `scripts/`, `shaders/`, `models/`, `ui/` | As in `res/`, each only if the game has some of its own |

Paths in the game's files are relative to its folder: `scripts/Spinner.lua`, `models/prism.obj`. What isn't there comes from the engine's `res/` ([details](../architecture/API_CONTRACTS.md#where-files-are-looked-up)).

`scripts/export.sh` packages only games in `res/games/` so far.

## Change the UI

The editor shows a game's pages while you write them, with their HTML, CSS and state under the picture: **View > UI pages** ([how](../architecture/EDITOR.md#ui-pages)).

VaporQube's UI lives in `res/games/vaporqube/ui/`: `templates/game.html`, `styles/game.css`, and `state/game.lua`. Add state under `data`, reference it with `{{ data.name }}` or a directive, and add handlers under `methods`. Handlers can call:

```lua
SetUIValue("data.gameStarted", true)  -- write a scalar, mark state dirty
RefreshUI()                           -- re-evaluate if dirty and queue a render
```

litehtml is not a browser: there is no live DOM. Read [UI](../architecture/UI_SYSTEM.md) first.

## Add a scene module

1. Add a Lua file under `res/games/<game>/scripts/` that returns a table.
2. Declare `_contract.role`, and optionally `requires` (roles to initialize first) and `needs` (engine capabilities).
3. Add its resource-relative path to the scene YAML `scripts:` list.
4. Implement `init(ctx)` if it needs resolved dependencies.

```lua
local module = {
    _contract = { role = "input", requires = {"game"}, needs = {"ui"} }
}

function module:init(ctx)
    self.game = ctx.game
end

return module
```

Use each role once per scene; unknown roles are accepted as custom roles with a warning. See [runtime contracts](../architecture/API_CONTRACTS.md).

## Add content as a table

One YAML file in the game's `tables/` folder, with its columns on top: see [Data tables](../architecture/DATA_TABLES.md). `examples/data-tables` is a small game made of three.

## Add an ECS component in C++

1. Define a plain struct under `include/components/`.
2. Add its `SparseSet<T>` and `GetComponentSet<T>()` specialization to `Registry`.
3. Register it (there is no `entity.emplace`):

```cpp
EntityID entity = Registry::GetInstance().RegisterEntity("Example");
Registry::GetInstance().RegisterComponent<MyComponent>(entity, MyComponent{/* fields */});
```

4. Extend scene YAML loading or Lua bindings only if content authors need it.
5. Add a headless test if the behavior doesn't need OpenGL.

## Add a system

Systems are static update passes under `src/systems/`. Loop with `Registry::ForEach<T>`, which walks the packed array, skips dead entities, and lets callbacks destroy entities safely (removal waits until the loop ends). Place the call deliberately in the frame: `Game::StepFrame` and `Game::Render` (`src/controllers/Game.cpp`) or `src/editor/Editor.cpp`. `HierarchySystem::Update` must run before anything reads `WorldTransform`.

```cpp
registry->ForEach<Tween>([delta](EntityID id, Tween &tween)
{
    if (tween.isActive)
        UpdateTween(id, tween, delta);
});
```

The reference is valid until the callback adds a component of the same type; re-fetch by ID after a call that can.

## Add a screen effect

One shader file in `res/shaders/effects/`: see [Screen effects](../architecture/API_CONTRACTS.md#screen-effects). `Lines.shader` is an example. The editor's [shader panel](../architecture/EDITOR.md#shader-panel) shows the picture while you write it. A preset, a ready-made combination, is one YAML file in its `presets/` folder.

## Add game-specific C++

Put it in `src/games/<game>/`. Those files are linked into the game executable, not the `core` library, so the engine stays game-agnostic.

## Add a dependency

Prefer existing dependencies. If one is needed, choose a system package (`find_package`), a pinned `FetchContent` download, or a submodule under `external/`, and wire it in the top-level `CMakeLists.txt`. Don't edit vendored sources. Update install steps in `README.md` and the license list in `REFERENCES.md`.

## Update documentation

- Keep current guidance in `README.md`, `docs/guides/`, or `docs/architecture/`; label speculative design as roadmap.
- Cite file paths and symbols, not line numbers or commit hashes.
- Update `docs/INDEX.md` and check relative links.
- Keep diagram `.mmd` sources beside their rendered SVG/PNG.
- Add user-visible changes to the `[Unreleased]` section of `CHANGELOG.md`.
