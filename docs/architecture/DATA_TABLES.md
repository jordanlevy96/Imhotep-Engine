# Data tables

A game's content as tables: a table for each kind of thing, a row for each thing, and everything about it in that row. A table is a text file in the game's folder `tables/`. The engine checks all of them before the game starts, and scripts read them.

Try the example from `build/`: `./imhotep --game ../examples/data-tables`. Change its tables in the editor, `./imhotep-editor --game ../examples/data-tables`, under View > Data tables ([how](EDITOR.md#data-tables)).

```yaml
# tables/things.yaml
columns:
  label: text
  picture: picture
  paint: { type: reference, table: paints }
  size: { type: number, min: 0.2, max: 2, default: 1 }
  moves: { type: choice, options: [stands, hops, slides], default: stands }
  distance: { type: number, min: 0, max: 2, when: { moves: [hops, slides] } }

rows:
  - name: tower
    label: Tower
    picture: textures/placeholders/tower.png
    paint: sky

  - name: crate
    label: Crate
    picture: textures/placeholders/crate.png
    paint: orange
    moves: hops
    distance: 0.6
```

- Every row has a `name`, different from the others in its table. Other tables refer to it by that name.
- `tablesPath` under `game:` in the game's config names another folder, for a game in `res/games/`.

## Columns

A column is its name and a type, or a type with more:

| Type | In the file | In Lua |
|---|---|---|
| `text` | `Tower` | The text |
| `number` | `0.6` | A number. `digits: 0` allows whole numbers only |
| `boolean` | `true` | `true` or `false` |
| `choice` | One of `options` | The text |
| `color` | `"#33aa55"` or `"#33aa5580"`, in quotes | The text. `DataTables.Rgb(text)` gives red, green, blue and solidity from 0 to 1 |
| `picture` | A file, or `{ picture: textures/figure.png, columns: 4 }` with any field of a [Sprite](API_CONTRACTS.md#pictures-in-the-scene) | A table for `RegisterSprite` |
| `reference` | The name of a row in `table` | That name |
| `references` | `[wood, iron]` | A list of names |
| `amounts` | `{ wood: 2, iron: 1 }`: how many of which rows in `table` | `{ wood = 2, iron = 1 }` |
| `pair` | `[2, 1]`, such as a size | `{ 2, 1 }` |

| Also | |
|---|---|
| `default` | What a row that leaves it out gets |
| `optional: true` | A row may leave it out, and scripts get nil. Without this or a default, every row needs a value |
| `unique: true` | No two rows have the same value |
| `min`, `max`, `digits` | The range of a `number`, a `pair` or `amounts`. Counts in `amounts` are whole unless `digits` says otherwise |
| `when: { moves: [hops, slides] }` | Only rows with one of these values in that column have this one. The other column is a `choice` or a `boolean` above it |
| `label`, `hint`, `group` | What the editor shows: a name for the column, a line under its control, and the part of the right panel that has it |

An option can have a label: `options: [small, { value: xl, label: Extra large }]`.

## Mistakes

With a mistake in any table the game doesn't start. The log lists all of them, with file, line, table, row and field:

```
tables/things.yaml:29: things, crate, paint: paints has no 'ornge'. Did you mean 'orange'?
tables/things.yaml:33: things, walker, seconds: is missing
```

This covers missing and unknown fields, wrong types and ranges, names that aren't in the other table, pictures without a file, and names or `unique` values that are there twice. `imhotep-scene-inspect --check` and the MCP tool `check_scene` find the same without starting a [game with its own folder](../guides/WORKFLOWS.md#make-a-game-in-its-own-folder).

## In scripts

```lua
local things, paints = DataTables.Get("things"), DataTables.Get("paints")

for _, thing in ipairs(things) do             -- in the file's order
    print(thing.name, paints[thing.paint].label)
end
print(things.crate.distance)                  -- or by name
```

- Scripts, scene modules and the page's state file can all use it, from their first line on. A script with settings or a [preview](API_CONTRACTS.md#script-previews) in the editor calls it inside a function, because the editor reads such a file without the engine.
- A table that doesn't exist is an error that lists those that do.
- References stay names, so what a game saves stays valid when a table changes. Look a row up in its table.
- Don't change the values. Everything that calls `Get` shares them.
- `pairs()` visits each row twice, by number and by name. Use `ipairs()`.

## Code

`DataTables` (`include/systems/DataTables.h`) reads and checks, without OpenGL or Lua, through `SourceText`. `SetDataTables` (`DataTablesLua.h`) hands them to scripts. `EngineCore` calls both before anything runs Lua code of the game.

To add a type of column: a value in `DataColumn::Type`, its name in `TypeNames`, its check in `CheckValue`, what Lua gets in `ToLua`, and in the editor its control in `RowReader::AddColumn` and what that writes in `MakeValue` (both in `TableEdit.cpp`), plus a line in `types` of `res/ui/state/editor.lua`.
