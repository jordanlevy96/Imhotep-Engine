/** @file DataTablesTests.cpp Data tables: reading them, finding mistakes, and what scripts get. */
#include "support/TestFiles.h"
#include "systems/DataTables.h"
#include "systems/DataTablesLua.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    /// A game's folder with tables of tools, what they are made of, and materials.
    struct Workshop
    {
        TemporaryDirectory directory{"imhotep-tables-test"};
        const ResourceFolders resources{directory.Path().generic_string()};

        Workshop()
        {
            Write("textures/saw.png", "not really a picture");
            Write("tables/materials.yaml", "columns:\n  label: text\nrows:\n  - name: wood\n    label: Wood\n  - name: iron\n    label: Iron\n");
        }

        void Write(const std::string &file, const std::string &text)
        {
            fs::create_directories((directory.Path() / file).parent_path());
            WriteFile(directory.Path() / file, text);
        }

        std::vector<std::string> Mistakes() const
        {
            std::vector<std::string> texts;
            const DataTables tables = DataTables::Load(resources);
            for (const auto &mistake : tables.GetMistakes())
            {
                texts.push_back(mistake.Describe());
            }
            return texts;
        }
    };

    using Texts = std::vector<std::string>;

    /// What went wrong in a script, or empty
    std::string ErrorIn(sol::state &lua, const std::string &script)
    {
        const auto result = lua.safe_script(script, sol::script_pass_on_error);
        if (result.valid())
        {
            return "";
        }
        const sol::error error = result;
        return error.what();
    }

    const std::string ToolColumns = R"(columns:
  kind: { type: choice, options: [hand, bench] }
  weight: { type: number, min: 0, max: 50 }
  needs: { type: amounts, table: materials }
  key: { type: text, optional: true, unique: true }
  slots: { type: number, digits: 0, when: { kind: bench } }
rows:
)";
}

TEST_CASE("The example's tables are right, and scripts get their values in the types of the columns")
{
    const std::string root = IMHOTEP_SOURCE_DIR;
    const DataTables tables = DataTables::Load({root + "/examples/data-tables", root + "/res/"});
    for (const auto &mistake : tables.GetMistakes())
    {
        FAIL_CHECK(mistake.Describe());
    }
    CHECK(tables.GetAll().size() == 3);

    sol::state lua;
    lua.open_libraries(sol::lib::base, sol::lib::string);
    SetDataTables(lua, tables);
    CHECK(ErrorIn(lua, R"(
        local things, paints = DataTables.Get("things"), DataTables.Get("paints")
        assert(#things == 3 and things[1].name == "tower" and things.tower == things[1])
        assert(things.crate.distance == 0.6 and things.crate.moves == "hops")
        assert(things.crate.size == 1, "a default")
        assert(things.tower.moves == "stands", "a default")
        assert(things.tower.distance == nil, "only what moves has one")
        assert(things.tower.picture.picture == "textures/placeholders/tower.png", "a file alone is a picture too")
        assert(things.walker.picture.columns == 4)
        assert(paints[things.tower.paint].parts.white == 3)
        local red, green, blue, solid = DataTables.Rgb("#ff0080")
        assert(red == 1 and green == 0 and blue > 0.5 and solid == 1)
        local found, reason = pcall(DataTables.Get, "thing")
        assert(not found and tostring(reason):find("There is colors, paints, things"), reason)
    )") == "");
}

TEST_CASE_FIXTURE(Workshop, "Every type of column arrives in Lua")
{
    Write("tables/tools.yaml", R"(columns:
  heavy: boolean
  size: { type: pair, digits: 0 }
  color: color
  fits: { type: references, table: materials }
  look: picture
  count: { type: number, digits: 0 }
  note: { type: text, optional: true }
rows:
  - name: band saw
    heavy: yes
    size: [2, 1]
    color: "#33aa5580"
    fits: [wood, iron]
    look: { picture: textures/saw.png, columns: 2, flip: true, facing: ground }
    count: 12
)");
    const DataTables tables = DataTables::Load(resources);
    CHECK(Mistakes() == Texts{});
    sol::state lua;
    lua.open_libraries(sol::lib::base, sol::lib::math);
    SetDataTables(lua, tables);
    CHECK(ErrorIn(lua, R"(
        local saw = DataTables.Get("tools")["band saw"]
        assert(saw.heavy == true)
        assert(saw.size[1] == 2 and saw.size[2] == 1)
        assert(saw.fits[1] == "wood" and #saw.fits == 2)
        assert(saw.look.columns == 2 and saw.look.flip == true and saw.look.facing == "ground")
        assert(tostring(saw.count) == "12", saw.count)
        assert(saw.color == "#33aa5580" and saw.note == nil)
    )") == "");
}

TEST_CASE_FIXTURE(Workshop, "A mistake in a row names the file, line, table, row and field")
{
    Write("tables/tools.yaml", ToolColumns + R"(  - name: saw
    kind: hand
    needs: { wod: 1 }
  - name: drill
    kind: bench
    wieght: 4
    weight: 80
    needs: { iron: 1.5 }
    slots: 2
  - name: clamp
    kind: hnad
    weight: light
    needs: [wood]
)");
    CHECK(Mistakes() == Texts{
        "tables/tools.yaml:8: tools, saw, weight: is missing",
        "tables/tools.yaml:10: tools, saw, needs: materials has no 'wod'. Did you mean 'wood'?",
        "tables/tools.yaml:13: tools, drill, wieght: there is no such column. Did you mean 'weight'?",
        "tables/tools.yaml:14: tools, drill, weight: must be from 0 to 50, not 80",
        "tables/tools.yaml:15: tools, drill, needs: iron must be a whole number, not '1.5'",
        "tables/tools.yaml:18: tools, clamp, kind: can't be 'hnad'. Did you mean 'hand'?",
        "tables/tools.yaml:19: tools, clamp, weight: must be a number, not 'light'",
        "tables/tools.yaml:20: tools, clamp, needs: must say how many of each, such as { first: 2, second: 1 }"});
}

TEST_CASE_FIXTURE(Workshop, "A column can be for some kinds only, and its values can be unique")
{
    Write("tables/tools.yaml", ToolColumns + R"(  - name: saw
    kind: hand
    weight: 1
    needs: {}
    key: 1
    slots: 3
  - name: lathe
    kind: bench
    weight: 9
    needs: {}
    key: 1
)");
    CHECK(Mistakes() == Texts{
        "tables/tools.yaml:13: tools, saw, slots: is only for rows whose kind is bench",
        "tables/tools.yaml:14: tools, lathe, slots: is missing",
        "tables/tools.yaml:18: tools, lathe, key: '1' is taken: saw has it too"});
}

TEST_CASE_FIXTURE(Workshop, "Rows need names of their own")
{
    Write("tables/tools.yaml", "columns:\n  label: text\nrows:\n  - label: A\n  - name: saw\n    label: B\n  - name: saw\n    label: C\n    label: D\n  - name: a/b\n    label: E\n  - 12\n");
    CHECK(Mistakes() == Texts{
        "tables/tools.yaml:4: tools, row 1: has no name",
        "tables/tools.yaml:7: tools, saw: there are two rows with this name",
        "tables/tools.yaml:9: tools, saw, label: is there twice",
        "tables/tools.yaml:10: tools, a/b: can't be a name. Use letters, with numbers, spaces, - and _ if you like",
        "tables/tools.yaml:12: tools, row 5: must be a list of fields, starting with name:"});
}

TEST_CASE_FIXTURE(Workshop, "Mistakes in the columns are found too")
{
    Write("tables/tools.yaml", R"(columns:
  label: txet
  name: text
  size: { type: number, mim: 1 }
  kind: { type: choice }
  part: { type: reference, table: material }
  slots: { type: number, when: { size: 2 } }
  count: { type: number, digits: 0, default: some }
  look: { type: picture, default: textures/none.png }
)");
    CHECK(Mistakes() == Texts{
        "tables/tools.yaml:2: tools, label: has a type that doesn't exist, 'txet'. Did you mean 'text'?",
        "tables/tools.yaml:3: tools, name: is there already: every row has one",
        "tables/tools.yaml:4: tools, size: can't have 'mim'. Did you mean 'min'?",
        "tables/tools.yaml:5: tools, kind: needs options, such as [small, large]",
        "tables/tools.yaml:6: tools, part: there is no table 'material'. Did you mean 'materials'?",
        "tables/tools.yaml:7: tools, slots: when needs a choice or boolean column above it, not 'size'",
        "tables/tools.yaml:8: tools, count: must be a whole number, not 'some'",
        "tables/tools.yaml:9: tools, look: there is no file 'textures/none.png'"});
}

TEST_CASE_FIXTURE(Workshop, "Files that aren't tables say so, and don't hide mistakes in others")
{
    Write("tables/broken.yaml", "columns:\n  label: [text\nrows: 3\n");
    Write("tables/empty.yaml", "");
    Write("tables/other.yaml", "columns: { label: text }\nrow: []\n");
    Write("tables/list.yaml", "columns: { label: text }\nrows: { saw: 1 }\n");
    const auto mistakes = Mistakes();
    REQUIRE(mistakes.size() == 4);
    CHECK(mistakes[0].rfind("tables/broken.yaml:", 0) == 0);
    CHECK(mistakes[1] == "tables/empty.yaml:1: empty: needs columns: and rows:");
    CHECK(mistakes[2] == "tables/list.yaml:2: list: rows must be a list, where each starts with - name:");
    CHECK(mistakes[3] == "tables/other.yaml:2: other: has no part 'row', only columns and rows");
}

TEST_CASE_FIXTURE(Workshop, "A picture has the fields of a Sprite component")
{
    Write("tables/tools.yaml", R"(columns:
  look: picture
rows:
  - name: saw
    look: { picture: textures/saw.png, colums: 2 }
  - name: drill
    look: textures/drill.png
  - name: file
    look: textures/saw.png
)");
    const auto mistakes = Mistakes();
    REQUIRE(mistakes.size() == 2);
    CHECK(mistakes[0].find("tables/tools.yaml:5: tools, saw, look: 'Sprite' has no field 'colums'") == 0);
    CHECK(mistakes[1] == "tables/tools.yaml:7: tools, drill, look: there is no file 'textures/drill.png'");
}

TEST_CASE_FIXTURE(Workshop, "Who uses a row can be found")
{
    Write("tables/tools.yaml", ToolColumns + "  - name: saw\n    kind: hand\n    weight: 1\n    needs: { iron: 1 }\n");
    Write("tables/boxes.yaml", "columns:\n  holds: { type: references, table: tools }\n  best: { type: reference, table: tools }\nrows:\n  - name: red box\n    holds: [saw]\n    best: saw\n");
    const DataTables tables = DataTables::Load(resources);
    CHECK(Mistakes() == Texts{});
    using Users = std::vector<std::pair<std::string, std::string>>;
    CHECK(tables.GetUsers("tools", "saw") == Users{{"boxes", "red box"}});
    CHECK(tables.GetUsers("materials", "iron") == Users{{"tools", "saw"}});
    CHECK(tables.GetUsers("materials", "wood") == Users{});
}

TEST_CASE("A game without tables has none, and a script that asks for one is told so")
{
    TemporaryDirectory directory("imhotep-no-tables-test");
    const DataTables tables = DataTables::Load(directory.Path().generic_string());
    CHECK(tables.GetAll().empty());
    CHECK(tables.GetMistakes().empty());
    sol::state lua;
    SetDataTables(lua, tables);
    CHECK(ErrorIn(lua, "DataTables.Get('tools')").find("there is no table 'tools'. The game has none") != std::string::npos);
}
