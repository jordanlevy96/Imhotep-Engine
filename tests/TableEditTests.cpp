/** @file TableEditTests.cpp Changes to data tables: what the editor's controls write into the files. */
#include "editor/TableEdit.h"
#include "support/TestFiles.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    const std::string Materials = R"(# What tools are made of
columns:
  label: text

rows:
  - name: wood
    label: Wood
  # The strong one
  - name: iron
    label: Iron
)";

    const std::string Tools = R"(columns:
  label: text
  kind: { type: choice, options: [hand, power] }
  watts: { type: number, min: 0, max: 500, digits: 0, when: { kind: power } }
  weight: { type: number, optional: true }
  heavy: { type: boolean, default: false }
  color: { type: color, optional: true }
  picture: { type: picture, optional: true }
  handle: { type: reference, table: materials, default: wood }
  parts: { type: amounts, table: materials, optional: true }
  works_on: { type: references, table: materials, optional: true }
  size: { type: pair, digits: 0, optional: true }

rows:
  - name: saw
    label: Saw          # the first one
    kind: power
    watts: 200
    parts: { wood: 1, iron: 2 }
    works_on: [wood]

  - name: hammer
    label: Hammer
    kind: hand
    size: [1, 3]
    picture: { picture: a.png, columns: 2, frames: 2 }
)";

    /// Two tables on disk that take over each change
    struct Workshop
    {
        TemporaryDirectory directory{"imhotep-table-edit-test"};
        const ResourceFolders resources{directory.Path().generic_string()};
        DataTables tables;
        std::string error;

        Workshop()
        {
            fs::create_directories(directory.Path() / "tables");
            for (const char *picture : {"a.png", "b.png", "c.png"})
            {
                WriteFile(directory.Path() / picture, "not really a picture");
            }
            WriteFile(directory.Path() / "tables/materials.yaml", Materials);
            WriteFile(directory.Path() / "tables/tools.yaml", Tools);
            Load();
        }

        void Load() { tables = DataTables::Load(resources); }
        const DataTable &Get(const std::string &name) const { return *tables.Find(name); }
        std::string Text(const std::string &table) const { return ReadFile(directory.Path() / ("tables/" + table + ".yaml")); }

        /// Writes what changed. The row it was about.
        std::string Take(const TableEdit::Change &change)
        {
            error = change.error;
            for (const auto &[path, text] : change.files)
            {
                WriteFile(path, text);
            }
            Load();
            return change.row;
        }

        void Set(const std::string &row, const std::string &key, const std::optional<std::string> &value)
        {
            Take(TableEdit::SetValue(tables, Get("tools"), row, key, value));
        }

        std::string Cell(const std::string &row, const std::string &column) const
        {
            const DataTable &tools = Get("tools");
            return TableEdit::GetText(*tools.Find(column), tools.GetValue(*tools.Find(column), tools.GetRow(row)));
        }

        std::vector<std::string> Rows(const std::string &table) const
        {
            std::vector<std::string> names;
            for (const auto &row : Get(table).GetRows())
            {
                names.push_back(DataTable::NameOf(row));
            }
            return names;
        }
    };

    using Names = std::vector<std::string>;

    /// A file's text with one part of it replaced
    std::string With(std::string text, const std::string &from, const std::string &to)
    {
        REQUIRE(text.find(from) != std::string::npos);
        return text.replace(text.find(from), from.size(), to);
    }

    const EditorSetting *Find(const std::vector<EditorSetting> &settings, const std::string &key)
    {
        const auto found = std::find_if(settings.begin(), settings.end(), [&](const EditorSetting &setting) { return setting.control.key == key; });
        return found == settings.end() ? nullptr : &*found;
    }
}

TEST_CASE("a value changes only its own line")
{
    Workshop shop;
    REQUIRE(shop.tables.GetMistakes().empty());
    shop.Set("saw", "label", "Big saw");
    CHECK(shop.Text("tools") == With(Tools, "label: Saw          # the first one", "label: Big saw          # the first one"));
    CHECK(shop.Text("materials") == Materials);
}

TEST_CASE("each kind of column takes the value of its control")
{
    Workshop shop;
    const auto check = [&](const std::string &row, const std::string &key, const std::optional<std::string> &value, const std::string &wanted)
    {
        CAPTURE(key);
        shop.Set(row, key, value);
        CHECK(shop.error == "");
        CHECK(shop.Cell(row, TableEdit::ColumnOf(key)) == wanted);
        CHECK(shop.tables.GetMistakes().empty());
    };
    check("saw", "watts", "350", "350");
    check("saw", "heavy", "true", "true");
    check("saw", "heavy", std::nullopt, "false");
    check("saw", "color", "rgba(255, 0, 0, 0.5)", "#ff000080");
    check("saw", "color", "#0f0", "#00ff00");
    check("saw", "handle", "iron", "iron");
    check("saw", "handle", std::nullopt, "wood");
    check("saw", "parts/iron", "5", "1 wood, 5 iron");
    check("saw", "parts/wood", "0", "5 iron");
    check("saw", "parts/+", "wood", "5 iron, 1 wood");
    check("saw", "works_on", "iron", "wood, iron");
    check("saw", "works_on", "wood", "iron");
    check("saw", "works_on", "wood, iron", "wood, iron");
    check("saw", "size/1", "4", "0 x 4");
    check("hammer", "size/0", "2", "2 x 3");
    check("hammer", "weight", "1.5", "1.5");
    check("hammer", "weight", "", "");
    CHECK(shop.Text("tools").find("weight: 1.5") == std::string::npos);
}

TEST_CASE("another picture forgets how the old one was cut")
{
    Workshop shop;
    shop.Set("hammer", "picture/picture/fps", "12");
    CHECK(shop.Text("tools").find("picture: { picture: a.png, columns: 2, frames: 2, fps: 12 }") != std::string::npos);
    shop.Set("hammer", "picture/picture/fps", std::nullopt);
    shop.Set("hammer", "picture/picture/picture", "b.png");
    CHECK(shop.Text("tools").find("picture: b.png\n") != std::string::npos);
    shop.Set("saw", "picture/picture/picture", "c.png");
    CHECK(shop.Cell("saw", "picture") == "c.png");
}

TEST_CASE("another choice takes away what no longer belongs to the row")
{
    Workshop shop;
    shop.Set("saw", "kind", "hand");
    CHECK(shop.Text("tools").find("watts: 200") == std::string::npos);
    CHECK(shop.tables.GetMistakes().empty());
    shop.Set("saw", "kind", "power");
    REQUIRE(shop.tables.GetMistakes().size() == 1);
    CHECK(shop.tables.GetMistakes()[0].column == "watts");
}

TEST_CASE("rows are added, copied, moved and deleted, with their comments")
{
    Workshop shop;
    CHECK(shop.Take(TableEdit::AddRow(shop.Get("tools"), "saw")) == "new");
    CHECK(shop.Rows("tools") == Names{"saw", "new", "hammer"});
    CHECK(shop.Cell("new", "kind") == "hand");
    REQUIRE(shop.tables.GetMistakes().size() == 1); // The label is for the user to write.
    CHECK(shop.tables.GetMistakes()[0].column == "label");

    CHECK(shop.Take(TableEdit::AddRow(shop.Get("tools"), "saw", "saw")) == "saw copy");
    CHECK(shop.Take(TableEdit::AddRow(shop.Get("tools"), "saw", "saw")) == "saw copy 2");
    CHECK(shop.Text("tools").find("  - name: saw copy 2\n    label: Saw\n    kind: power\n    watts: 200\n    parts: { wood: 1, iron: 2 }\n") != std::string::npos);

    shop.Take(TableEdit::MoveRow(shop.Get("tools"), "hammer", -1));
    CHECK(shop.Rows("tools") == Names{"saw", "saw copy 2", "saw copy", "hammer", "new"});
    CHECK(TableEdit::MoveRow(shop.Get("tools"), "saw", -1).files.empty());
    CHECK(TableEdit::MoveRow(shop.Get("tools"), "new", 1).files.empty());

    CHECK(shop.Take(TableEdit::RemoveRow(shop.tables, shop.Get("tools"), "new")) == "hammer");
    CHECK(shop.Take(TableEdit::RemoveRow(shop.tables, shop.Get("tools"), "saw copy")) == "hammer");
    CHECK(shop.Take(TableEdit::RemoveRow(shop.tables, shop.Get("tools"), "saw copy 2")) == "hammer");
    CHECK(shop.Text("tools") == Tools);
}

TEST_CASE("a row that others use can't be deleted")
{
    Workshop shop;
    const auto change = TableEdit::RemoveRow(shop.tables, shop.Get("materials"), "iron");
    CHECK(change.files.empty());
    CHECK(change.error == "Can't delete iron: saw in tools uses it.");
}

TEST_CASE("another name is written wherever the old one was")
{
    Workshop shop;
    CHECK(shop.Take(TableEdit::RenameRow(shop.tables, shop.Get("materials"), "wood", "oak")) == "oak");
    std::string tools = With(Tools, "default: wood", "default: oak");
    tools = With(tools, "{ wood: 1, iron: 2 }", "{ iron: 2, oak: 1 }");
    CHECK(shop.Text("tools") == With(tools, "works_on: [wood]", "works_on: [oak]"));
    CHECK(shop.Text("materials") == With(Materials, "name: wood", "name: oak"));
    CHECK(shop.tables.GetMistakes().empty());

    CHECK(shop.Take(TableEdit::RenameRow(shop.tables, shop.Get("materials"), "oak", "iron")) == "oak");
    CHECK(shop.error == "There is already one named iron in materials.");
    shop.Take(TableEdit::RenameRow(shop.tables, shop.Get("materials"), "oak", "a/b"));
    CHECK(shop.error.find("'a/b' can't be a name") == 0);
}

TEST_CASE("a new column is one that rows may leave out")
{
    Workshop shop;
    using Type = DataColumn::Type;
    const auto add = [&](const std::string &name, Type type, const std::string &of = "")
    { shop.Take(TableEdit::AddColumn(shop.tables, shop.Get("tools"), name, type, of)); };
    add("price", Type::Number);
    add("shelf", Type::Choice, "top, bottom");
    add("made_of", Type::Reference, "materials");
    CHECK(shop.error == "");
    CHECK(shop.tables.GetMistakes().empty());
    REQUIRE(shop.Get("tools").Find("shelf"));
    CHECK(shop.Get("tools").Find("shelf")->options.size() == 2);
    CHECK(shop.Text("tools").find("  made_of: { type: reference, table: materials, optional: true }\n") != std::string::npos);

    for (const auto &[name, of] : {std::pair{"two words", "materials"}, {"price", "materials"}, {"other", "nowhere"}})
    {
        CAPTURE(name);
        const auto change = TableEdit::AddColumn(shop.tables, shop.Get("tools"), name, Type::Reference, of);
        CHECK(change.files.empty());
        CHECK_FALSE(change.error.empty());
    }
}

TEST_CASE("a row's controls fit its columns")
{
    const Workshop shop;
    using Kind = SettingControl::Kind;
    const auto saw = TableEdit::GetSettings(shop.tables, shop.Get("tools"), "saw");
    const auto kindOf = [&](const std::string &key) { REQUIRE_MESSAGE(Find(saw, key), key); return Find(saw, key)->control.kind; };
    CHECK(saw.front().control.key == "name");
    CHECK(kindOf("watts") == Kind::Slider);
    CHECK(Find(saw, "watts")->across == doctest::Approx(0.4));
    CHECK(kindOf("weight") == Kind::Text); // It has no ends.
    CHECK(kindOf("heavy") == Kind::Choice);
    CHECK_FALSE(Find(saw, "heavy")->authored); // The column's default
    CHECK(kindOf("handle") == Kind::Choice);
    CHECK(kindOf("color") == Kind::Color);
    CHECK(kindOf("works_on") == Kind::Choice);
    CHECK(Find(saw, "works_on")->control.several);
    CHECK(kindOf("parts/iron") == Kind::Slider);
    CHECK_FALSE(Find(saw, "parts/+")); // Both materials are in it.
    CHECK(kindOf("picture/picture/picture") == Kind::Text);

    const auto hammer = TableEdit::GetSettings(shop.tables, shop.Get("tools"), "hammer");
    CHECK_FALSE(Find(hammer, "watts"));
    REQUIRE(Find(hammer, "parts/+"));
    CHECK(Find(hammer, "parts/+")->control.options.size() == 2);
    REQUIRE(Find(hammer, "size/1"));
    CHECK(Find(hammer, "size/1")->value == "3");
    CHECK(TableEdit::GetSettings(shop.tables, shop.Get("tools"), "nothing").empty());
}
