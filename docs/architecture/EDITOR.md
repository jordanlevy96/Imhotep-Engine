# Editor

Build the editor with the normal project build. Its executable is `build/imhotep-editor`; run it from `build/` so resource paths resolve.

The editor loads `res/conf/editor_settings.yaml` and opens a saved scene through its Scene view. It uses the shared `EngineCore`, an HTML/CSS/Lua interface, and `SceneViewport` for scene drawing and picking.

## Scene authoring and play

The Scene view can create, open, and save scene YAML. It supports adding, renaming and deleting objects, editing position, rotation and scale, assigning render components, pictures or Lua scripts, changing script settings, configuring scene modules and capabilities, and saving a scene to a selected path. The editor keeps edits in a scene session and reports validation and save errors in its UI.

**Play** runs the game in the scene view ([below](#playing)), with the game configuration that the Game tab names. **Use Configuration** only checks that file.

`imhotep-editor --scene <file.yaml>` opens that scene at the start.

### Playing

![VaporQube running in the scene view, with a sun that was moved and not saved](images/play-in-editor.png)

| Do | With | Or |
|---|---|---|
| Play the open scene in the scene view | **Play**, in the menu bar | Ctrl/Cmd+P |
| Stop, and see the scene as it was | **Stop** | Ctrl/Cmd+P |
| Pause everything, and go on | **Pause**, **Go on** | Ctrl/Cmd+Shift+P |
| Go on for one tick | **Step** | Ctrl/Cmd+Alt+P |
| Play in a window of its own | Tools > Play in its own window, or the Game tab | |

- The game gets the scene, shaders and UI pages as they are in the editor. Nothing has to be saved first, and Play saves nothing.
- The game has the keyboard until you click outside of it, and Esc goes to it too. The line over the game says who has the keyboard. The keys in the table are always the editor's.
- The picture is what a player sees, at the size of the game's window, scaled to fit the view.
- You can go on editing. The changes show the next time you press Play.
- **Pause** stops the whole game, menus included. That is apart from a pause that the game makes itself. Keys and clicks wait for the next tick.
- The first error of a script shows over the game. The rest is in the output file that the Game tab names. If the game crashes or hangs, the editor and its unsaved changes stay.
- Playing works on macOS and Linux.

How it works: the game is a process of its own, so it has its own Lua state, objects and graphics, and can't harm the editor. `PlaySession` starts it, with the unsaved text in a file (`--drafts`, read by `SourceText`). In the scene view, `ViewLink` joins the two: finished pictures go through shared memory, and input, pauses and errors through a pair of sockets. `EditorHost` is the game's side of it. It takes the place of the window (`WindowHost`), so games and the rest of the engine don't notice. `GameView` is the editor's side. The game draws one picture for each frame of the editor, and ends when the editor is gone. [Flow](diagrams/editor-play-flow.mmd).

### Games in their own folder

Enter the game's folder as the scene path and press **Open**, or start with `imhotep-editor --game <folder>`. That opens the scene the game starts with. A path to one of its scenes works too: the editor finds the game by the `conf/settings.yaml` in a folder around the scene.

While such a scene is open:

- Files are looked up in the game's folder first, then in the engine's `res/` ([details](API_CONTRACTS.md#where-files-are-looked-up)).
- The Game tab shows the folder, and plays with the game's own `conf/settings.yaml`.
- **New** suggests the game's `scenes/`, and the [UI pages view](#ui-pages) has the game's own pages.

Opening one of the engine's scenes leaves the game again.

## Renaming and deleting objects

Select an object and use the buttons under its name, the Edit menu, or a key: F2 renames, Delete (or Backspace, the delete key of a Mac) deletes. Enter takes the new name, Esc forgets it. Each is one undo step, and undo selects what it brings back.

- A new name also goes to the `Lighting` components that use the object as their light. Lua code that looks the object up with `GetEntityByName` needs the change by hand.
- An object with a script can't be renamed, because the game finds the script's table by the object's name.
- An object that others use as their light can't be deleted. The error names one that does.

## Moving and turning objects

Type the numbers in the inspector, or drag in the scene view. Select an object first, then drag:

| Part | To |
|---|---|
| The object, or the white dot in its middle | Move it in the plane that faces you most: sideways and up from the front, over the ground from above |
| An arrow | Move it along X (red), Y (green) or Z (blue) |
| A ring | Turn it around that axis, in whole degrees |

- One drag is one undo step. Esc during a drag puts the object back.
- Positions are rounded to about one pixel, so zoom in for finer ones. Values that a drag doesn't change stay as they are.
- Each ring changes one of the three rotation values. They apply in order (X, then Y, then Z), so the red and green rings tilt along with the later values.
- An arrow that points at you is hidden. Turn the view to reach it.
- The handles show for every object that a move changes something for. An object without a model whose script puts everything in places of its own, such as VaporQube's board, sky and ground, has none, and the inspector says so. A script's things move along when they are children of its object (`AddChild`), like the flying shapes.

`TransformGizmo` places the handles and `TransformDrag` turns the mouse's way into numbers, both without drawing. `ScreenLines` draws them, and can draw any other lines over the scene.

## Looking around

The scene view opens where the scene's `editorCamera` or else its `camera` says, or behind and above the origin. The mouse in the view moves it:

| Do | To |
|---|---|
| Drag beside the selected object, or with Alt | Turn around the selected object, or else the middle of the scene |
| Drag with the right or middle button, or with Shift | Slide sideways, up and down |
| Scroll | Zoom |
| F, or View > Look at selected | Bring the selected object into view |
| Home, or **Reset view** in the menu bar | Go back to where the scene opened |

This is the editor's own view. It is not saved, not part of undo, and the game doesn't see it, with one exception:

- **View > Perspective on/off** shows the scene [without perspective](API_CONTRACTS.md#camera), or with it again. What you look at keeps its size.
- **Tools > Put game camera here** writes this view into the scene's `camera`, so the game starts from it and the scene opens there. **Remove game camera** takes it out. Both can be undone.

A scene with an `editorCamera` opens there instead. `EditorCamera` does the moving, `Editor::HandleViewDrag` reads the mouse.

The sky, its sun and a light that follows that sun stay behind the scene while the view turns, as seen by a camera that looks along -Z (`RenderSystem::SetSkyInWorld`). In the game the sky stays on the screen, whatever the camera does.

## Script settings

An object whose Lua script lists its settings gets a Settings tab in the inspector: sliders, buttons and text, in groups. The list is in the script ([format](API_CONTRACTS.md#script-settings)); `SkyBackground.lua`, `TiledBackground.lua` and `FlyingProps.lua` have one.

- Dragging changes the scene view as you go. One drag is one undo step.
- Click a value to type it, and press Enter.
- Save writes the value to the object's component in the scene file. Reset takes it out again, so the script's own value counts.
- The mouse wheel over the inspector scrolls a long group.

The scene view also shows what scripts make, if the script has a [preview](API_CONTRACTS.md#script-previews): in VaporQube the sky, the ground, the board with a few blocks and the flying shapes. They stand still, are never saved in the scene, and change with the object's settings. Click any of them to select the object whose script made it.

## Pictures

The inspector's **Picture** tab shows a [picture](API_CONTRACTS.md#pictures-in-the-scene) at the selected object's place: click one of the files in the resource folder, or type a part of its name to find it. The object then has a Settings tab with sliders and buttons for the picture:

- **Picture**: the file, standing or flat, size, layer, shadow, mirrored, smooth or sharp.
- **Frames**: how the file is cut, which frames play and how fast. They play in the scene view too.
- **Pivot**: the spot of the picture that is at the object's position. The white dot shows it. Put it where the picture touches the ground, because that decides what covers what.

A picture is placed like any other object: click it, drag it, or use its arrows. Clicks go through the see-through parts of its file, and the outline follows its shape. **View > Perspective on/off** and **Tools > Put game camera here** set the angle ([looking around](#looking-around)).

## Saving

Save changes only the lines of the scene file that you edited. Comments, order, quotes and spacing stay, and a save without edits leaves the file as it was. MCP edit sessions save the same way.

- A comment belongs to what it is on, or right above. It moves along when that object, component or effect moves, and it goes when that is removed. Undo brings it back, also after a save.
- A comment with a blank line under it, such as a heading for a group of objects, stays when the objects near it go.
- Anything new is added after what is there, in the same layout.
- An object that is renamed keeps its comments. An object that is removed while a nearly identical one takes its place counts as renamed.
- Values shared with a YAML anchor (`&name`, `*name`) are written out in full once one of them is edited.

Save starts from the file as it was when you opened it, so changes made to it in another program since then are overwritten. Open the scene again after editing its file by hand.

Before writing, the new text is read back and compared with the scene. If it doesn't match, the whole file is written from the data instead, without comments, so no scene data is lost. `YamlText::Update` in `include/util/YamlText.h` does this for any YAML file.

## Light

The inspector's Light tab (also Tools > Light) sets the [scene's light](API_CONTRACTS.md#light-and-color): the sun's height, side, strength, shadows and color, the light from the surroundings, and the brightness. The controls work like [script settings](#script-settings), and any scene has them.

- **Light comes from**: *The sun in the sky* makes the light follow the sun that the sky shows. Then move that sun in the settings of the sky's object.
- **Height** and **Around** stand for `sun.direction`; Reset takes both out.
- Touching a sun setting in a scene without a sun gives it one.
- Lamps are objects, so set them there.

## Screen effects

The inspector's Effects tab (also Tools > Screen effects) lists what happens to the scene's finished picture, in order. The effects and how to write one are in [Screen effects](API_CONTRACTS.md#screen-effects).

- **Add effect** lists general effects: Bloom, Color, Lens, Lines, Noise, Pixels and Wave. Combine them freely, also the same one twice.
- **Presets** lists ready-made combinations. Use replaces the list, Add puts the preset after it. Its effects are then ordinary ones, to tune, reorder or remove.
- Click an effect in the list to see its settings, which work like [script settings](#script-settings).
- On/Off keeps an effect in the list without drawing it. Move up and Move down change the order, which matters: a Bloom after Lines makes the lines glow.
- **Up to here** shows the picture as it is after that effect, or before all of them, to see what each one adds. Only the scene view changes.
- An effect that can't be drawn is marked, and its settings say why.
- The selection outline and clicks ignore effects, so with curved glass they are a little off near the edges.

### Shader panel

**Show code** (also Tools > Effect code) opens the selected effect's file under its picture. Drag the edge above it to resize it.

- Click a line to see what its words mean. The notes come from `res/shaders/words.yaml`.
- Type, and the picture follows a moment later. While a line has a mistake, the picture stays as the last version that worked, and the line says what is wrong. Click the mistake below the code to go there.
- A new [setting](API_CONTRACTS.md#screen-effects) gets its slider as soon as its line is complete.
- Until you save, only this editor sees the change. **Save** (Ctrl/Cmd+S with the cursor in the code) writes the shader file, which changes the effect in every scene that has it. Closing the editor asks you to save first.
- Undo and redo work on the code while the cursor is in it, and on the scene otherwise. Ctrl/Cmd+/ switches lines off and on.
- Hold Ctrl/Cmd and drag a number sideways to turn it.
- **Open in my code editor** saves the file and opens it in Visual Studio Code, or in the system's text editor without it. For another one, set the environment variable `IMHOTEP_CODE_EDITOR` to its command. macOS and Linux only.
- In a [game with its own folder](#games-in-their-own-folder), the panel shows and saves the game's version of an effect if it has one.
- What any program saves in `shaders/effects/` or `shaders/include/`, of the game or the engine, shows within a second, also while the panel is closed. If the same file has unsaved changes here, you choose which version stays.

## UI pages

View > UI pages shows the pages of the game: menus, score panels, everything made of HTML. The page is drawn by the engine, in the shape of the game's window, with its code under it.

- **Pages** lists the HTML files in the folder of the game's page (`htmlPath` in its configuration, which the Game tab names). A page without a style or state file of its own uses the game's.
- **Screens** lists the parts of the page that have a `v-if` of their own, such as a start menu or a pause menu. Click one to see it and to go to its code. The editor finds values for the page's state that show it.
- **Behind the page** is the game's scene, seen from where the game looks, or nothing. When another scene is open, a button opens the game's.
- **Size on this display** shows on a Retina display only. A page is half as big there unless its game [sets the size](API_CONTRACTS.md#window-and-ui-size). The editor starts with Normal when it finds that call in the game's scripts.
- On the right are the page's values. **What shows** has those that decide which parts are there, **Values** has the others. They change only the picture, never a file.
- Under the page is the same code panel as for [effects](#shader-panel), with the tabs **HTML**, **CSS** and **State** (the Lua file). Type, and the page follows a moment later.
- While the code is unfinished, such as with a missing end tag, the page stays as it last was, and the mistake shows at its line.
- **Save** (Ctrl/Cmd+S) writes all of the page's changed files. Undo and redo work on the code. Until you save, the files stay as they are. Closing the editor asks you to save first.
- **New page** makes a page with a style and a state file. To show it in a game, name it in the game's configuration.

Buttons in the picture don't run. The state file is loaded for its values, and its `computed` functions run; what needs a running game is empty here.

### Shaping a page with the mouse

![A title that is being moved: its outline and handles, its CSS below, its colors on the right](images/shape-ui-page.png)

Click anything in the picture. It gets an outline, its HTML and the CSS rule that sets its look are at hand in the code, and the **Element** tab on the right shows what can change. Then drag:

| Part | To |
|---|---|
| An edge or a corner | Change the size. Where the code sets no size, the padding changes, so the box still fits its words |
| A bar inside an edge | Change the padding, on both sides if they are the same. With Shift, on this side only |
| A small dot outside an edge | Change the margin on that side |
| The element itself | Move it: by `left`, `top` and the like if it has a `position`, by its margins otherwise |
| An edge, with Alt | Set a width or height, also where the code has none |

- A drag writes ordinary CSS into the rule the element already follows, the strongest one that sets the value. Shorthands, units, comments and layout stay. One drag is one undo step.
- **Changes go to** names that rule and says how many places in the page use it, because they all change. **Only this one** writes to the element's `style` attribute instead, and so does an element without a rule of its own.
- The names at the top are the elements around it. Click one to select it. Esc lets go.
- **Size**, **Padding**, **Margin**, **Text** and **Colors** have the same values as sliders and a color picker. Click a value to type it. The picker also offers the colors that the page already has.
- In the code, hold Ctrl/Cmd and drag a number sideways. This works in shaders too.

Not with the mouse, so change these in the code: rules for `:hover`, the order of elements, gradients, and values that the page's state sets (`:style`). There are no controls for `box-shadow`, `gap` and padding in `em`, because the engine doesn't draw them.

How it works: `TemplateParser` marks each element with its place in the template, `HTMLRendererMT::SetInspector` hands out the laid-out page on the render thread, and `PageElements` keeps its boxes and matched rules. `PageCode` leads from there to the code, `ElementStyle` finds and writes the CSS through `StyleText`, and `ElementHandles` turns the mouse's way into values.

## Data tables

![A table of things with their pictures, and the fields of the selected row on the right](images/data-tables.png)

View > Data tables shows the [tables](DATA_TABLES.md) of the open game as sheets: a row for each thing, a column for each fact about it.

- **Add definition** makes a row below the selected one. Type its name, and Tab or Enter goes on to the next cell. What still has to be filled in is red.
- Click a cell to select it. Click it again, press Enter or just type to change it. Clicking elsewhere keeps what was typed, Esc doesn't. The arrow keys move over the sheet, and Delete empties a cell, or deletes the row from its name.
- On the right are all fields of the row: sliders for numbers with a `min` and a `max`, buttons for choices and links to other tables, a color picker, and the pictures of the game and the engine to click on. A picture's frames, size and pivot are there too.
- Another name for a row is written in every table that refers to it. A row that others use can't be deleted.
- A paler value is the column's default. A dark cell is a field that this kind of row doesn't have (`when`).
- **To fix** lists the mistakes in all tables. Click one to go there. Scripts in the scene view keep the last tables without mistakes, and Play waits until there are none.
- **Add column** and **New table** make those. **Show file** has the rest, such as ranges and defaults: the file under the sheet, where the notes say what its words mean.
- **Save** (Ctrl/Cmd+S) writes all changed tables, with their comments and layout. The scene view shows the changes before that. Undo and redo work on the tables, one step for a change, also when it is in several files.

## Menus and closing

The menu bar is data: `menus` at the top of `res/ui/state/editor.lua`. Most items run the same method as a button. Shortcut keys are in `Editor::HandleEditorInput`.

Closing with unsaved changes (window button, Esc, Ctrl/Cmd+Q or File > Quit) asks: Save and quit, Quit without saving, or Cancel. A failed save keeps the editor open and shows why. Esc first closes an open menu or leaves the text field.

Side panels take at most 38% of the window's width each. The mouse wheel over the left one scrolls the object list.

## Undo and redo

`SceneSession` keeps the last 100 scene states, shared with the MCP session tools.

- Undo: Ctrl/Cmd+Z. Redo: Ctrl/Cmd+Shift+Z or Ctrl/Cmd+Y. The Scene view also has Undo/Redo.
- One run of typing in a field is one step, and so is one drag of a slider or an object.
- In the UI pages view, undo and redo work on the code, and in the data tables view on the tables.
- Open and New clear the history. Undoing past a save marks the scene unsaved.
- Edits an MCP client makes in the open editor (see [MCP server](../guides/MCP_SERVER.md#live-editor)) are steps here too.

Current flow diagrams: [Editor interaction](diagrams/editor-current-flow.mmd) and [play session](diagrams/editor-play-flow.mmd).

## Viewport

The editor reads the viewport rectangle from the laid-out UI bounds. It renders the scene directly into that rectangle on the OpenGL thread. The viewport resizes to the rectangle, and click coordinates are converted between the UI's top-left origin and OpenGL's bottom-left origin. Picking uses an offscreen entity-ID pass.

The selected entity gets a 3-point orange outline (`SelectionOutline`): its silhouette goes into an offscreen mask, and a full-screen pass draws the outline around it. It shows through other objects and never shows triangle edges. `Begin`/`AddMesh`/`AddShape`/`End` takes several meshes and pictures, ready for multi-select.

The UI pages view draws the scene there too, behind the page, without the outline and the handles. Its size follows the UI layout and framebuffer size, including high-resolution displays.

## Main implementation files

- `src/editor/Editor.cpp` — startup, UI state, input, and frame rendering.
- `src/editor/SceneViewport.cpp` and `include/editor/SceneViewport.h` — scene rendering, selection, and picking.
- `src/editor/EditorCamera.cpp` — turns, slides and zooms the scene view.
- `src/editor/TransformGizmo.cpp` — the selected object's arrows and rings, and what dragging them does.
- `src/editor/ScreenLines.cpp` and `res/shaders/ScreenLines.shader` — lines over the scene view.
- `src/editor/ScriptPreview.cpp` — reads scripts' settings and runs the previews.
- `src/editor/LightSettings.cpp` — turns the scene's light into controls and back.
- `src/editor/CodePanel.cpp` — the code under the picture, for effects, UI pages and data tables: open files, unsaved code, changes from other programs. `CodeBox.cpp` is the box to type in, and `CodeLanguage.cpp` has the colors, comments and notes of each kind of file. Unsaved code reaches the engine through `SourceText`, and `ShaderMistakes` finds the lines in what graphics drivers say.
- `src/editor/EditorUIView.cpp` — the UI pages view. `UIPage.cpp` is the page without a window: its HTML, screens and values. `PageSource.cpp` reads the code for its parts and its mistakes.
- `src/editor/EditorUIElement.cpp` — the selected element of a page: clicks, drags and its settings. `EditorColorPick.cpp` is the color picker, `ColorText.cpp` reads and writes colors.
- `src/editor/EditorTables.cpp` — the data tables view. `TableEdit.cpp` has what it does without a window: a row's fields as controls, and each change as new text for the files. `PictureThumbnail.cpp` makes pictures small enough for the page.
- `src/editor/PictureSettings.cpp` — turns an object's picture into controls and back.
- `src/editor/EffectSettings.cpp` — reads effect shaders' settings. `SettingControl.cpp` has what it shares with scripts.
- `src/editor/SelectionOutline.cpp` and `res/shaders/SelectionMask.shader`, `SelectionOutline.shader` — selection outline.
- `src/editor/SceneDocument.cpp` and `SceneSession.cpp` — scene files and edits.
- `src/editor/EditorPlay.cpp`, `PlaySession.cpp` and `GameView.cpp` — playing: the buttons and keys, the process of the game, and its picture and input. `src/controllers/EditorHost.cpp` is the part in the game, `src/util/ViewLink.cpp` the connection.
- `res/ui/editor.html`, `res/ui/styles/editor.css`, and `res/ui/state/editor.lua` — editor interface.
- `res/conf/editor_settings.yaml` — editor configuration.

The editor and viewport use the main thread's OpenGL context. Keep their OpenGL work on that thread.
