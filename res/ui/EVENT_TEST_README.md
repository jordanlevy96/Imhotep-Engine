# Event test UI

A manual test page for UI events and `v-table`: `templates/event_test.html`, `styles/event_test.css`, and `state/event_test.lua`. Event and directive behavior is documented in [UI](../../docs/architecture/UI_SYSTEM.md).

## Load it

Nothing loads this page by default. Swap it in where a game or the editor sets up its UI:

```cpp
auto state = std::make_shared<LuaUIState>();
state->LoadStateFile("../res/ui/state/event_test.lua");

ReactiveUI &ui = ReactiveUI::GetInstance();
ui.BindLuaState(state);
ui.RegisterTemplateWithDirectives("event_test", ReactiveUI::LoadTemplateFromFiles(
    "../res/ui/templates/event_test.html", "../res/ui/styles/event_test.css"));

HTMLRendererMT &renderer = HTMLRendererMT::GetInstance();
renderer.SetEventHandlers(ui.GetEventHandlers());  // captured with the next LoadHTML
renderer.LoadHTML(ui.GetRenderedHTML());
```

## What to check

| Section | Expected |
|---|---|
| Click | One click increments the counter by exactly 1 |
| Mouse enter/leave | Boxes 1 and 2 (`@mouseenter`/`@mouseleave`) and box 3 (`@mouseover`/`@mouseout`) update status on entry and exit |
| Mouse down/up | Holding the button shows "PRESSING..."; release reports the press duration |
| `v-table` | Two tables render with headers; "Refresh Data" replaces their rows |
| Combined | Click, hover, and press counters on one card update independently |
| Event log | Every event appears newest first with a timestamp; "Clear Log" empties it |

Handlers also print `[EventTest]` lines to the console.

## Troubleshooting

- **Handler doesn't run**: the name must match a function in the state's `methods` table exactly; look for `[ReactiveUI] ... event dispatch failed` in the log.
- **Hover doesn't fire**: the frame loop must call `UpdateHoverState()` with the cursor position.
- **Table missing**: the data needs `columns` (or `headers`) and `rows` (or `data`); look for a `v-table` error in the log.
