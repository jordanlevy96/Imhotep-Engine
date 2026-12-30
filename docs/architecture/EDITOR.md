# Editor

Build the editor with the normal project build. Its executable is `build/imhotep-editor`; run it from `build/` so resource paths resolve.

The editor loads `res/conf/editor_settings.yaml` and opens a saved scene through its Scene view. It uses the shared `EngineCore`, an HTML/CSS/Lua interface, and `SceneViewport` for scene drawing and picking.

## Scene authoring and play

The Scene view can create, open, and save scene YAML. It supports adding objects, editing position and scale, assigning render components or Lua scripts, changing script settings, configuring scene modules and capabilities, and saving a scene to a selected path. The editor keeps edits in a scene session and reports validation and save errors in its UI.

The Game view plays the saved scene in a separate process, with the game configuration in its box. **Use Configuration** only checks that file. The editor tracks and stops the process it starts. Runtime gameplay uses its own registry and Lua state; unsaved editor changes do not become the runtime scene.

`imhotep-editor --scene <file.yaml>` opens that scene at the start.

## Script settings

An object whose Lua script lists its settings gets a Settings tab in the inspector: sliders, buttons and text, in groups. The list is in the script ([format](API_CONTRACTS.md#script-settings)); `SkyBackground.lua`, `TiledBackground.lua` and `FlyingProps.lua` have one.

- Dragging changes the scene view as you go. One drag is one undo step.
- Click a value to type it, and press Enter.
- Save writes the value to the object's component in the scene file. Reset takes it out again, so the script's own value counts.
- The mouse wheel over the inspector scrolls a long group.

The scene view shows sky and ground, because their scripts ask for it with `editorPreview`. It shows nothing else that scripts add when the game runs, such as VaporQube's playing field and flying shapes. The light, exposure and other `environment` settings have no controls yet, apart from the [screen effects](#screen-effects).

## Saving

Save changes only the lines of the scene file that you edited. Comments, order, quotes and spacing stay, and a save without edits leaves the file as it was. MCP edit sessions save the same way.

- A comment belongs to what it is on, or right above. It moves along when that object, component or effect moves, and it goes when that is removed. Undo brings it back, also after a save.
- A comment with a blank line under it, such as a heading for a group of objects, stays when the objects near it go.
- Anything new is added after what is there, in the same layout.
- An object that is renamed keeps its comments. An object that is removed while a nearly identical one takes its place counts as renamed.
- Values shared with a YAML anchor (`&name`, `*name`) are written out in full once one of them is edited.

Save starts from the file as it was when you opened it, so changes made to it in another program since then are overwritten. Open the scene again after editing its file by hand.

Before writing, the new text is read back and compared with the scene. If it doesn't match, the whole file is written from the data instead, without comments, so no scene data is lost. `YamlText::Update` in `include/util/YamlText.h` does this for any YAML file.

## Screen effects

The inspector's Effects tab (also Tools > Screen effects) lists what happens to the scene's finished picture, in order. The effects and how to write one are in [Screen effects](API_CONTRACTS.md#screen-effects).

- **Add effect** lists general effects: Bloom, Color, Lens, Lines, Noise, Pixels and Wave. Combine them freely, also the same one twice.
- **Presets** lists ready-made combinations. Use replaces the list, Add puts the preset after it. Its effects are then ordinary ones, to tune, reorder or remove.
- Click an effect in the list to see its settings, which work like [script settings](#script-settings).
- On/Off keeps an effect in the list without drawing it. Move up and Move down change the order, which matters: a Bloom after Lines makes the lines glow.
- An effect that can't be drawn is marked, and its settings say why. After fixing a shader file, open the scene again.
- The selection outline and clicks ignore effects, so with curved glass they are a little off near the edges.

## Menus and closing

The menu bar is data: `menus` at the top of `res/ui/state/editor.lua`. Most items run the same method as a button. Shortcut keys are in `Editor::HandleEditorInput`.

Closing with unsaved changes (window button, Esc, Ctrl/Cmd+Q or File > Quit) asks: Save and quit, Quit without saving, or Cancel. A failed save keeps the editor open and shows why. Esc first closes an open menu.

Side panels take at most 38% of the window's width each. The mouse wheel over the left one scrolls the object list.

## Undo and redo

`SceneSession` keeps the last 100 scene states, shared with the MCP session tools.

- Undo: Ctrl/Cmd+Z. Redo: Ctrl/Cmd+Shift+Z or Ctrl/Cmd+Y. The Scene view also has Undo/Redo.
- One run of typing in a field is one step, and so is one drag of a slider.
- Open and New clear the history. Undoing past a save marks the scene unsaved.
- Edits an MCP client makes in the open editor (see [MCP server](../guides/MCP_SERVER.md#live-editor)) are steps here too.

Current flow diagrams: [Editor interaction](diagrams/editor-current-flow.mmd) and [play session](diagrams/editor-play-flow.mmd).

## Viewport

The editor reads the viewport rectangle from the laid-out UI bounds. It renders the scene directly into that rectangle on the OpenGL thread. The viewport resizes to the rectangle, and click coordinates are converted between the UI's top-left origin and OpenGL's bottom-left origin. Picking uses an offscreen entity-ID pass.

The selected entity gets a 3-point orange outline (`SelectionOutline`): its silhouette goes into an offscreen mask, and a full-screen pass draws the outline around it. It shows through other objects and never shows triangle edges. `Begin`/`AddMesh`/`End` takes several meshes, ready for multi-select.

The viewport is hidden when the active view is not `scene`. Its size follows the UI layout and framebuffer size, including high-resolution displays.

## Main implementation files

- `src/editor/Editor.cpp` — startup, UI state, input, and frame rendering.
- `src/editor/SceneViewport.cpp` and `include/editor/SceneViewport.h` — scene rendering, selection, and picking.
- `src/editor/ScriptPreview.cpp` — reads scripts' settings and runs the previews.
- `src/editor/EffectSettings.cpp` — reads effect shaders' settings. `SettingControl.cpp` has what it shares with scripts.
- `src/editor/SelectionOutline.cpp` and `res/shaders/SelectionMask.shader`, `SelectionOutline.shader` — selection outline.
- `src/editor/SceneDocument.cpp`, `SceneSession.cpp`, and `PlaySession.cpp` — scene files, edits, and owned game process.
- `res/ui/editor.html`, `res/ui/styles/editor.css`, and `res/ui/state/editor.lua` — editor interface.
- `res/conf/editor_settings.yaml` — editor configuration.

The editor and viewport use the main thread's OpenGL context. Keep their OpenGL work on that thread. The UI Template view shows, previews and creates templates, but their code can't be edited there yet. A template's CSS also restyles the editor while its preview shows.
