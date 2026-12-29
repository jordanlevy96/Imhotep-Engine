# Engine overview

Imhotep is a C++17/OpenGL engine. `EngineCore` sets up the window, renderer, Lua and optional Python scripting, entity registry, and UI. The game and editor executables share these services through the `core` library. Game-specific C++ (VaporQube's test modes) lives in `src/games/<game>/` and links only into the game executable.

## Engine parts

![Engine subsystems](diagrams/engine-subsystems.svg)

[Editable diagram](diagrams/engine-subsystems.mmd) · [PNG](diagrams/engine-subsystems.png)

## UI flow

HTML and CSS templates use Lua state. `TemplateParser` evaluates a template into HTML. A worker thread lays out and draws it with litehtml; the main thread uploads the finished pixels to OpenGL.

![UI data flow](diagrams/ui-data-flow.svg)

[Editable diagram](diagrams/ui-data-flow.mmd) · [PNG](diagrams/ui-data-flow.png)

## State updates and clicks

![Reactive update sequence](diagrams/reactive-update-sequence.svg)

[Editable diagram](diagrams/reactive-update-sequence.mmd) · [PNG](diagrams/reactive-update-sequence.png)

![Click dispatch sequence](diagrams/click-dispatch-sequence.svg)

[Editable diagram](diagrams/click-dispatch-sequence.mmd) · [PNG](diagrams/click-dispatch-sequence.png)

`SetUIValue` changes Lua UI state and marks it dirty. `RefreshUI` evaluates the template when needed and queues an HTML render. UI event handlers resolve to methods in the Lua state. See [UI details](UI_SYSTEM.md).

## Scene and frame flow

Scene YAML selects Lua modules and entities. `SceneLoader` checks module roles and dependencies, then initializes modules in dependency order. During a frame, scripts and tweens update, `HierarchySystem` computes world matrices, `RenderSystem` draws the sun's shadow map (`ShadowMap`), and render systems draw the scene, alike objects together (`DrawPlan`, `InstanceBuffer`), into an offscreen picture with smooth edges (`SceneTarget`), which is copied to the window before the UI is composited. See [runtime contracts](API_CONTRACTS.md).

## Source of truth

The diagrams summarize responsibilities. For exact behavior, use the implementation in `src/`, public interfaces in `include/`, and build options in `CMakeLists.txt`.
