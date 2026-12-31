# UI

The UI uses HTML and CSS templates with a Lua state table. It is rendered with litehtml, not a web browser.

The editor's [UI pages view](EDITOR.md#ui-pages) shows a page while you write it.

## Rendering

`TemplateParser` evaluates template expressions and directives into a complete HTML string. A worker thread lays out and draws that string into pixels. The main/OpenGL thread uploads the pixels and composites the UI over the scene. The worker does not call OpenGL.

The parser supports interpolation (`{{ expression }}`), `v-if`, `v-for`, `v-table`, `v-model`, `v-html`, class binding, attribute binding (`:attr` / `v-bind:attr`), and event attributes (`@event` / `v-on:event`). Supported HTML and CSS depend on litehtml and Imhotep's custom container.

- Interpolated values and static text are HTML-escaped. Use `v-html` for trusted markup. `<style>` and `<script>` content is passed through unchanged.
- `v-for="item in list"` or `v-for="(item, key) in list"` iterates arrays in index order (`key` is the 1-based Lua index) and other tables with `pairs()`. Loop variables are visible to every directive inside the loop, including nested `v-for`, `v-if`, and `:class`. A nil collection renders nothing.
- In event handlers inside a loop, loop variable references such as `select(item.id)` are replaced with Lua literals (`select(3)`, `select("name")`) because handlers run after the loop has finished.
- `v-table="expr"` renders a table from `{columns = {...}, rows = {{...}, ...}}` (`headers` and `data` also work). Put it on a `<table>`: its children are replaced by a generated `<thead>` and `<tbody>` with escaped cell text.
- `:class` accepts object syntax (`{active: cond, 'is-open': cond}`) or a Lua expression. Other bound attributes are left out when the value is `nil` or `false`.
- Broken expressions are logged once and evaluate to empty/false. If evaluation throws, the previous output is kept.

## State refresh

UI state files return a table with `data` and may provide `computed` and `methods` tables. `SetUIValue(path, value)` updates a supported scalar (`int`, `double`, `string`, or `bool`) and marks the state dirty. It does not render by itself. `RefreshUI()` evaluates the template if state is dirty and queues it for rendering.

The template parse and Lua expressions are cached. Each queued render creates a new litehtml document and renders the complete result; there is no live DOM or partial-region redraw. Submitting HTML identical to the last submission (with the same event handlers) is skipped, so callers may push the rendered HTML every tick.

## Events

Template event attributes are replaced with internal IDs linked to handler expressions. The handlers are captured together with the HTML they belong to, so a frame is never hit-tested with another evaluation's handlers. After layout, the renderer records their bounds (hidden elements are skipped; equal z-index keeps DOM order, so later elements win). The main thread hit-tests those bounds and calls the matching method in the Lua `methods` table. Coordinates are converted from window to framebuffer pixels for hit testing. If no C++ click handler consumes an event, the window manager can queue it for Lua input handling.

Supported events: `click`, `mousedown` and `mouseup` (a pressed element still gets `mouseup` if the cursor leaves it), `mousemove` (a pressed element with a `mousemove` handler gets every move, also outside its bounds), `mouseover`/`mouseenter`, and `mouseout`/`mouseleave`. The event's `across` is the cursor's place on the element, from 0 at its left edge to 1 at its right, which is what a slider needs, and `down` is the same from its top edge to its bottom one. A handler with an argument gets the event after it, as in `select(self, value, event)`. Handler forms:

- `@click="onClick"` calls `methods.onClick(self)`.
- `@click="select(item.id)"` calls `methods.select(self, value)`; the argument is looked up in the state table, then evaluated as a Lua expression.
- `@mousedown="onPress($event)"` passes an event table with `x`, `y` (CSS pixels), `button`, `elemId`, and `type`.

A click goes to the element with the highest `z-index` of its own; its parents' don't count. Give every clickable element in an overlay one.

`res/ui/templates/event_test.html` exercises each of these; see [its guide](../../res/ui/EVENT_TEST_README.md).

## Thread ownership

- Main/OpenGL thread: `LoadHTML`, `UpdateHTML`, `Resize`, `Render`, OpenGL resources, and published front-buffer reads.
- HTML worker: litehtml document/layout/draw work and writes to the back buffer.
- Mutexes protect buffer publication and hit-test bounds. Hit-test bounds are published as immutable snapshots, so mouse input does not copy them.
- By default a CSS pixel is a framebuffer pixel, so a page looks half as big on a Retina display. `SetPixelRatio(WindowManager::GetPixelRatio())` keeps its size and draws it at full resolution; the editor does this, and a game can [from Lua](API_CONTRACTS.md#window-and-ui-size). Layout and events then use CSS pixels, and element bounds stay in framebuffer pixels.
- Resizing to 0x0 (a minimized window) is ignored. The UI texture follows the size of the published frame, so a frame rendered before a resize is stretched until the resized one arrives.
- Text uses a sans UI font (San Francisco or Helvetica on macOS, DejaVu Sans or Liberation Sans on Linux, Segoe UI or Arial on Windows). A `font-family` naming monospace, Courier, Consolas, Menlo or Monaco gets the monospace font (Menlo, DejaVu Sans Mono, Liberation Mono, Consolas or Courier New). `font-weight` 600+ is drawn bold.
- The software renderer draws rounded corners (`border-radius`, with one border style on all four sides), and linear gradients. Radial and conic gradients use their first color. With `overflow` set to anything but `visible`, an element cuts off what runs past the inside of its padding, always with square corners. Not supported: `gap`, `box-shadow`, scrolling an `overflow` box, and `em` padding and margins (they resolve to 0, so use `px`). An absolutely positioned child of a flex container still gets a share of it, so keep overlays outside.

See [the UI diagrams](CURRENT_ARCHITECTURE.md) and [runtime contracts](API_CONTRACTS.md). Implementation: `src/systems/TemplateParser.cpp`, `src/systems/ReactiveUI.cpp`, and `src/systems/HTMLRendererMT.cpp`.
