/** @file EditorTables.cpp The editor's tables view: a game's data tables as sheets, with a row's fields as controls. */
#include "editor/Editor.h"

#include "controllers/ScriptManager.h"
#include "editor/PictureSettings.h"
#include "editor/TableEdit.h"
#include "systems/DataTablesLua.h"
#include "systems/LuaUIState.h"
#include "util/ConfigLoader.h"
#include "util/InputEvent.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>

namespace fs = std::filesystem;

namespace
{
    using Type = DataColumn::Type;

    constexpr const char *kSheet = "leaveCell"; ///< Handler of the element that holds the rows
    constexpr const char *kTyped = "data.controls.text";
    constexpr size_t kMostMistakes = 8;
    constexpr size_t kMostPictures = 24;

    bool IsMissing(const std::string &mistake) { return mistake == "is missing"; }

    std::string PictureKey(const std::string &column) { return column + "/" + PictureSettings::Prefix + "picture"; }
}

bool Editor::IsTablesViewOpen() const
{
    const auto view = m_reactiveUI->GetLuaState()->GetValue("data.activeView");
    return view.is<std::string>() && view.as<std::string>() == "tables";
}

const DataTable *Editor::GetOpenTable() const
{
    return m_tableView.tables.Find(m_tableView.table);
}

void Editor::LoadTables(const std::string &config)
{
    Config game;
    m_tableView.folder = ConfigLoader::LoadConfig(config, game) ? game.TablesPath : "";
    ReloadTables();
}

void Editor::ReloadTables()
{
    m_tableView.tables = DataTables::Load(conf.GetResources(), m_tableView.folder);
    if (m_tableView.tables.GetMistakes().empty()) // Scripts keep the last ones that they can use.
    {
        SetDataTables(ScriptManager::GetInstance().GetLuaState(), m_tableView.tables);
    }
}

std::string Editor::GetTableFolder() const
{
    return (fs::path(conf.GamePath.empty() ? conf.ResourcePath : conf.GamePath) / m_tableView.folder).lexically_normal().generic_string();
}

void Editor::OnTableChanged()
{
    if (m_tableView.taking)
    {
        return; // Whoever changes several files at once reads them when all are done.
    }
    ReloadTables();
    m_tableView.stale = true;
    if (m_tableView.shown)
    {
        ShowTables();
    }
    else
    {
        ShowTablesInScene();
    }
}

void Editor::ShowTablesInScene()
{
    if (m_tableView.stale)
    {
        m_tableView.stale = false;
        m_scriptPreview.Clear();
        ShowScripts();
    }
}

void Editor::UpdateTablesView()
{
    TableView &view = m_tableView;
    const bool open = IsTablesViewOpen();
    if (open != view.shown)
    {
        view.shown = open;
        m_reactiveUI->DispatchEvent("click", "focusInput('')", {}); // What was typed in belongs to the other view.
        if (open)
        {
            LoadTables(conf.GetResources().Find(m_reactiveUI->GetLuaState()->GetValue("data.play.configPath").as<std::string>()));
            ShowTables();
            if (const DataTable *table = GetOpenTable())
            {
                m_codePanel.ShowTab(table->path); // It had other files until now.
            }
        }
        else
        {
            ShowTablesInScene();
            UpdateControls();
        }
        return;
    }
    if (!open)
    {
        return;
    }
    // Undo and the code's tabs can go to another table.
    if (const DataTable *table = GetOpenTable(); table && table->path != m_codePanel.GetPath())
    {
        for (const DataTable &other : view.tables.GetAll())
        {
            if (other.path == m_codePanel.GetPath())
            {
                view.table = other.name;
                view.firstRow = view.firstColumn = 0;
                ShowTables();
                break;
            }
        }
    }
    const std::string filter = GetPictureFilter();
    if (MeasureSheet() || filter != view.pictureFilter)
    {
        view.pictureFilter = filter;
        ShowTables();
    }
}

bool Editor::MeasureSheet()
{
    int x = 0, y = 0, width = 0, height = 0;
    if (!m_htmlRenderer->TryFindInteractiveElementBoundsByHandler("click", kSheet, x, y, width, height))
    {
        return false;
    }
    const glm::ivec2 size = glm::ivec2(glm::vec2(width, height) / m_windowManager->GetPixelRatio());
    const bool other = size != m_tableView.size || m_windowManager->GetPixelRatio() != m_tableView.pixelRatio;
    m_tableView.size = size;
    m_tableView.pixelRatio = m_windowManager->GetPixelRatio();
    return other;
}

void Editor::ShowGroupOf(const std::string &column)
{
    const DataTable *table = GetOpenTable();
    if (const DataColumn *shown = !table || table->columns.empty() ? nullptr : column == DataTable::Name ? &table->columns.front() : table->Find(column))
    {
        CallUIMethod("showControlGroup", shown->group);
    }
}

void Editor::SelectCell(const std::string &row, const std::string &column)
{
    TableView &view = m_tableView;
    view.row = row;
    view.column = column;
    view.follows = true;
    ShowTables();
    ShowGroupOf(column);
}

void Editor::MoveCell(int across, int down)
{
    const DataTable *table = GetOpenTable();
    if (!table)
    {
        return;
    }
    const auto step = [](const std::vector<std::string> &names, const std::string &from, int by)
    {
        const auto place = std::find(names.begin(), names.end(), from) - names.begin();
        return names.empty() ? from : names[static_cast<size_t>(std::clamp<long>(place + by, 0, static_cast<long>(names.size()) - 1))];
    };
    std::vector<std::string> rows;
    std::vector<std::string> columns{DataTable::Name};
    for (const auto &row : table->GetRows())
    {
        rows.push_back(DataTable::NameOf(row));
    }
    for (const auto &column : table->columns)
    {
        columns.push_back(column.name);
    }
    SelectCell(step(rows, m_tableView.row, down), step(columns, m_tableView.column, across));
}

bool Editor::EditCell(bool replace)
{
    const DataTable *table = GetOpenTable();
    const DataColumn *column = table ? table->Find(m_tableView.column) : nullptr;
    const auto control = FindControl(m_tableView.column);
    if (!control)
    {
        return false; // Its parts are on the right.
    }
    if (column && column->type == Type::Boolean)
    {
        if (!replace)
        {
            m_codePanel.StartStep();
            SetControl(column->name, TableEdit::GetText(*column, table->GetValue(*column, table->GetRow(m_tableView.row))) == "true" ? "false" : "true");
        }
        return !replace;
    }
    if (control->kind == SettingControl::Kind::Choice)
    {
        return false;
    }
    m_reactiveUI->DispatchEvent("click", "editControl('" + m_tableView.column + "')", {});
    m_selectionStart = replace ? 0 : m_selectionEnd; // The next letter takes the place of what is selected.
    m_tableView.inCell = true;
    ShowTables();
    return true;
}

bool Editor::TakeTypedCell()
{
    if (!IsTablesViewOpen() || m_focusedInputField != kTyped)
    {
        return true;
    }
    const bool taken = ApplyControlText();
    const std::string error = m_reactiveUI->GetLuaState()->GetValue("data.controls.error").as<std::string>();
    m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
    m_tableView.inCell = false;
    if (!taken)
    {
        m_tableView.error = error;
        ShowTables();
    }
    return taken;
}

bool Editor::HandleTableKey(const std::string &key, int mods)
{
    const bool shift = mods == InputMods::Shift;
    if (IsOverlayOpen() || (mods != 0 && !shift))
    {
        return false;
    }
    if (m_focusedInputField == kTyped && m_tableView.inCell)
    {
        const bool next = key == "TAB" || key == "ENTER"; // A row is filled in from left to right.
        if (!next && key != "UP" && key != "DOWN")
        {
            return false;
        }
        if (TakeTypedCell())
        {
            next ? MoveCell(shift ? -1 : 1, 0) : MoveCell(0, key == "UP" ? -1 : 1);
        }
        return true;
    }
    if (!m_focusedInputField.empty() || m_tableView.row.empty())
    {
        return false;
    }
    const std::map<std::string, glm::ivec2> ways = {{"UP", {0, -1}}, {"DOWN", {0, 1}}, {"LEFT", {-1, 0}}, {"RIGHT", {1, 0}}, {"TAB", {shift ? -1 : 1, 0}}};
    if (const auto way = ways.find(key); way != ways.end())
    {
        MoveCell(way->second.x, way->second.y);
        return true;
    }
    if (key == "ENTER" || key == "F2")
    {
        EditCell(false);
        return true;
    }
    if (key == "DELETE" || key == "BACKSPACE") // The second is the delete key of a Mac.
    {
        const DataTable *table = GetOpenTable();
        m_codePanel.StartStep();
        TakeTableChange(m_tableView.column == DataTable::Name ? TableEdit::RemoveRow(m_tableView.tables, *table, m_tableView.row)
                                                              : TableEdit::SetValue(m_tableView.tables, *table, m_tableView.row, m_tableView.column, std::nullopt));
        return true;
    }
    return false;
}

bool Editor::TakeTableChange(const TableEdit::Change &change)
{
    TableView &view = m_tableView;
    view.error = change.error;
    if (!change.error.empty())
    {
        ShowTables();
        return false;
    }
    view.taking = true;
    m_codePanel.EditAll(change.files, GetOpenTable() ? GetOpenTable()->path : "");
    view.taking = false;
    view.follows = view.follows || view.row != change.row;
    view.row = change.row;
    if (change.files.empty())
    {
        ShowTables();
    }
    else
    {
        OnTableChanged();
    }
    if (const DataTable *table = GetOpenTable(); table && table->GetRow(view.row).IsDefined())
    {
        m_codePanel.PointAt(table->path, table->GetRow(view.row).Mark().line + 1);
    }
    return true;
}

void Editor::StepTables(bool redo)
{
    m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
    m_tableView.error.clear();
    m_tableView.taking = true;
    m_codePanel.StepLast(redo);
    m_tableView.taking = false;
    m_tableView.follows = true;
    OnTableChanged();
}

void Editor::OpenTable(const std::string &name)
{
    TableView &view = m_tableView;
    view.table = name;
    view.row.clear();
    view.column.clear();
    view.rowPlace = 0;
    view.firstRow = view.firstColumn = 0;
    view.error.clear();
    if (const DataTable *table = GetOpenTable())
    {
        m_codePanel.ShowTab(table->path);
    }
    ShowTables();
}

void Editor::AddTableMethods(sol::table methods)
{
    // Each of these first takes over what is still being typed, as a spreadsheet does.
    methods["openTable"] = [this](sol::table, const std::string &name)
    {
        TakeTypedCell();
        OpenTable(name);
    };
    methods["pickCell"] = [this](sol::table, const std::string &cell) // Such as 3:color
    {
        TakeTypedCell();
        const DataTable *table = GetOpenTable();
        const auto rows = table ? table->GetRows() : std::vector<YAML::Node>();
        const size_t row = static_cast<size_t>(std::atoi(cell.c_str()));
        const std::string column = cell.substr(cell.find(':') + 1);
        if (row >= rows.size())
        {
            return;
        }
        const std::string name = DataTable::NameOf(rows[row]);
        m_tableView.error.clear();
        if (name == m_tableView.row && column == m_tableView.column)
        {
            EditCell(false);
            return;
        }
        SelectCell(name, column);
    };
    methods[kSheet] = [this](sol::table) { TakeTypedCell(); };
    methods["addRow"] = [this](sol::table, bool copy)
    {
        TakeTypedCell();
        if (const DataTable *table = GetOpenTable())
        {
            m_codePanel.StartStep();
            m_tableView.column = DataTable::Name;
            TakeTableChange(TableEdit::AddRow(*table, m_tableView.row, copy ? m_tableView.row : ""));
            ShowGroupOf(DataTable::Name);
            EditCell(true); // For its name
        }
    };
    methods["removeRow"] = [this](sol::table)
    {
        TakeTypedCell();
        if (const DataTable *table = GetOpenTable())
        {
            m_codePanel.StartStep();
            TakeTableChange(TableEdit::RemoveRow(m_tableView.tables, *table, m_tableView.row));
        }
    };
    methods["moveRow"] = [this](sol::table, int by)
    {
        TakeTypedCell();
        if (const DataTable *table = GetOpenTable())
        {
            m_codePanel.StartStep();
            m_tableView.follows = true;
            TakeTableChange(TableEdit::MoveRow(*table, m_tableView.row, by));
        }
    };
    methods["toggleTableCode"] = [this](sol::table)
    {
        TakeTypedCell();
        auto state = m_reactiveUI->GetLuaState();
        state->SetValue("data.tables.codeOpen", !state->GetValue("data.tables.codeOpen").as<bool>());
        ShowTables();
    };
    methods["goToMistake"] = [this](sol::table, int index)
    {
        TakeTypedCell();
        const auto mistakes = m_tableView.tables.GetMistakes();
        if (index < 0 || static_cast<size_t>(index) >= mistakes.size())
        {
            return;
        }
        const TableMistake &mistake = mistakes[static_cast<size_t>(index)];
        OpenTable(mistake.table);
        const DataTable *table = GetOpenTable();
        if (table && table->GetRow(mistake.row).IsDefined() && (mistake.column.empty() || table->Find(mistake.column)))
        {
            SelectCell(mistake.row, mistake.column.empty() ? DataTable::Name : mistake.column);
            return;
        }
        // The sheet has no cell for it.
        m_reactiveUI->GetLuaState()->SetValue("data.tables.codeOpen", true);
        ShowTables();
        m_codePanel.GoTo(std::max(mistake.line, 1));
    };
    methods["createTable"] = [this](sol::table) { CreateTable(); };
    methods["createColumn"] = [this](sol::table) { CreateColumn(); };
    methods["pickTablePicture"] = [this](sol::table, const std::string &file)
    {
        m_reactiveUI->DispatchEvent("click", "focusInput('')", {}); // What was typed was only to find it.
        m_codePanel.StartStep();
        SetControl(PictureKey(m_tableView.column), file);
    };
    methods["scrollTableRows"] = [this](sol::table, int rows)
    {
        m_tableView.firstRow = std::max(m_tableView.firstRow + rows, 0);
        ShowTables();
    };
    methods["scrollTableColumns"] = [this](sol::table, int columns)
    {
        m_tableView.firstColumn = std::max(m_tableView.firstColumn + columns, 0);
        ShowTables();
    };
}

bool Editor::CreateTable()
{
    auto state = m_reactiveUI->GetLuaState();
    const auto name = state->GetValue("data.tables.newTable").as<std::string>();
    const bool isName = !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-'; });
    const fs::path path = fs::path(GetTableFolder()) / (name + DataTables::Extension);
    std::error_code error;
    m_tableView.error = m_tableView.folder.empty()           ? "This game's configuration can't be read, so there is no place for its tables."
                        : !isName                            ? "A table needs a name of letters, numbers, - and _."
                        : m_tableView.tables.Find(name) || fs::exists(path, error) ? "There is already a table " + name + "."
                                                             : "";
    if (m_tableView.error.empty())
    {
        fs::create_directories(path.parent_path(), error);
        std::ofstream file(path, std::ios::binary);
        file << TableEdit::StartTable();
        file.close();
        m_tableView.error = file ? "" : "Can't write " + path.generic_string();
    }
    if (!m_tableView.error.empty())
    {
        ShowTables();
        return false;
    }
    state->SetValue("data.tables.newTable", std::string());
    ReloadTables();
    m_tableView.stale = true;
    ShowTables(); // Offers its code, which OpenTable() goes to.
    OpenTable(name);
    return true;
}

bool Editor::CreateColumn()
{
    const DataTable *table = GetOpenTable();
    if (!table)
    {
        return false;
    }
    auto state = m_reactiveUI->GetLuaState();
    const auto text = [&](const char *field) { return state->GetValue(std::string("data.tables.") + field).as<std::string>(); };
    const std::string name = text("newColumn");
    Type type = Type::Text;
    for (const Type other : {Type::Number, Type::Boolean, Type::Choice, Type::Color, Type::Picture, Type::Reference, Type::References, Type::Amounts, Type::Pair})
    {
        type = text("newType") == DataColumn::NameOf(other) ? other : type;
    }
    TableEdit::Change change = TableEdit::AddColumn(m_tableView.tables, *table, name, type, text(type == Type::Choice ? "newOptions" : "newTarget"));
    change.row = m_tableView.row;
    m_codePanel.StartStep();
    if (!TakeTableChange(change))
    {
        return false;
    }
    state->SetValue("data.tables.adding", false);
    state->SetValue("data.tables.newColumn", std::string());
    SelectCell(m_tableView.row, name);
    return true;
}

std::string Editor::GetPictureFilter() const
{
    const auto state = m_reactiveUI->GetLuaState();
    const DataTable *table = GetOpenTable();
    const DataColumn *column = table ? table->Find(m_tableView.column) : nullptr;
    if (!column || column->type != Type::Picture)
    {
        return "-"; // None are shown.
    }
    const bool typing = m_focusedInputField == kTyped && state->GetValue("data.controls.editing").as<std::string>() == PictureKey(column->name);
    const std::string typed = typing ? state->GetValue(kTyped).as<std::string>() : "";
    const std::string now = TableEdit::GetText(*column, table->GetValue(*column, table->GetRow(m_tableView.row)));
    return column->name + "/" + (typed == now ? "" : typed); // Until something else is typed, all of them
}

void Editor::ShowTablePictures()
{
    const DataTable *table = GetOpenTable();
    const DataColumn *column = table ? table->Find(m_tableView.column) : nullptr;
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    sol::table tiles = lua.create_table();
    size_t found = 0;
    if (column && column->type == Type::Picture)
    {
        const std::string filter = GetPictureFilter().substr(column->name.size() + 1);
        const std::string now = TableEdit::GetText(*column, table->GetValue(*column, table->GetRow(m_tableView.row)));
        const int size = static_cast<int>(48.0f * m_tableView.pixelRatio);
        for (const auto &file : PictureSettings::ListFiles(conf.GetResources()))
        {
            if (file.find(filter) != std::string::npos && ++found <= kMostPictures)
            {
                YAML::Node picture(file);
                if (file == now)
                {
                    picture = table->GetValue(*column, table->GetRow(m_tableView.row)); // Cut as it is here
                }
                tiles.add(lua.create_table_with("file", file, "on", file == now, "image", m_thumbnails.Get(conf.GetResources(), picture, size)));
            }
        }
    }
    auto state = m_reactiveUI->GetLuaState();
    state->SetValue("data.tables.pictures", tiles);
    state->SetValue("data.tables.pictureKey", column && column->type == Type::Picture ? PictureKey(column->name) : std::string());
    state->SetValue("data.tables.morePictures", static_cast<int>(found - std::min(found, kMostPictures)));
}

std::string Editor::GetFieldMistake(const std::string &column) const
{
    for (const TableMistake &mistake : m_tableView.tables.GetMistakes())
    {
        if (mistake.table == m_tableView.table && mistake.row == m_tableView.row && mistake.column == column)
        {
            std::string text = IsMissing(mistake.text) ? "This is missing" : mistake.text;
            text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
            return text + (text.back() == '?' ? "" : ".");
        }
    }
    return "";
}

void Editor::ShowTables()
{
    TableView &view = m_tableView;
    if (!view.shown)
    {
        return;
    }
    auto state = m_reactiveUI->GetLuaState();
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    if (!GetOpenTable() && !view.tables.GetAll().empty())
    {
        view.table = view.tables.GetAll().front().name;
        view.row.clear();
    }

    std::set<std::string> wrong;
    std::map<std::pair<std::string, std::string>, std::string> cells; ///< Mistakes of the open table, by row and column
    sol::table mistakes = lua.create_table();
    for (const TableMistake &mistake : view.tables.GetMistakes())
    {
        wrong.insert(mistake.table);
        if (mistake.table == view.table)
        {
            cells.try_emplace({mistake.row, mistake.column.empty() ? DataTable::Name : mistake.column}, mistake.text);
        }
        if (mistakes.size() < kMostMistakes)
        {
            mistakes.add(lua.create_table_with("index", static_cast<int>(mistakes.size()), "where", mistake.Where(), "text", mistake.text));
        }
    }
    sol::table list = lua.create_table();
    for (const DataTable &table : view.tables.GetAll())
    {
        list.add(lua.create_table_with("name", table.name, "count", static_cast<int>(table.GetRows().size()), "on", table.name == view.table,
                                       "wrong", wrong.count(table.name) != 0));
    }
    state->SetValue("data.tables.list", list);
    state->SetValue("data.tables.mistakes", mistakes);
    state->SetValue("data.tables.moreMistakes", static_cast<int>(view.tables.GetMistakes().size() - mistakes.size()));
    state->SetValue("data.tables.folder", view.folder);
    state->SetValue("data.tables.name", GetOpenTable() ? view.table : std::string());

    if (const DataTable *table = GetOpenTable())
    {
        ShowSheet(*table, cells);
    }
    ShowTablePictures();
    state->SetValue("data.tables.row", view.row);
    state->SetValue("data.tables.column", view.column);
    state->SetValue("data.tables.error", view.error);
    UpdateControls(); // Lists the row's fields, and offers the code.
    state->SetValue("data.tables.unsaved", !m_codePanel.GetUnsaved().empty());
    state->MarkDirty();
}

void Editor::ShowSheet(const DataTable &table, const std::map<std::pair<std::string, std::string>, std::string> &mistakes)
{
    TableView &view = m_tableView;
    auto state = m_reactiveUI->GetLuaState();
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    const std::vector<YAML::Node> rows = table.GetRows();

    // After an undo the row can be gone. Then the one in its place is selected.
    const auto placeOf = [&](const std::string &name)
    { return static_cast<int>(std::find_if(rows.begin(), rows.end(), [&](const YAML::Node &row) { return DataTable::NameOf(row) == name; }) - rows.begin()); };
    const int count = static_cast<int>(rows.size());
    view.rowPlace = placeOf(view.row) < count ? placeOf(view.row) : std::clamp(view.rowPlace, 0, std::max(count - 1, 0));
    view.row = count > 0 ? DataTable::NameOf(rows[static_cast<size_t>(view.rowPlace)]) : "";
    if (!table.Find(view.column))
    {
        view.column = DataTable::Name;
    }

    // Sizes in whole pixels. Letters are about half as wide as the font is high.
    const float font = state->GetValue("data.fontSize").as<float>();
    const float letter = font * 0.48f;
    const bool hasPictures = std::any_of(table.columns.begin(), table.columns.end(), [](const DataColumn &column) { return column.type == Type::Picture; });
    const int rowHeight = static_cast<int>(std::lround(font * (hasPictures ? 2.7f : 1.8f)));
    const int headHeight = static_cast<int>(std::lround(font * 1.8f));
    const int thumbnail = rowHeight - 8;

    struct Column
    {
        const DataColumn *data = nullptr; ///< None for the name
        std::string name;
        std::string label;
        int width = 0;
    };
    std::vector<Column> columns{{nullptr, DataTable::Name, DataTable::Name, 0}};
    for (const DataColumn &column : table.columns)
    {
        columns.push_back({&column, column.name, column.label, 0});
    }
    for (Column &column : columns)
    {
        const bool isPicture = column.data && column.data->type == Type::Picture;
        size_t longest = isPicture ? 0 : 6;
        for (const YAML::Node &row : isPicture ? std::vector<YAML::Node>() : rows)
        {
            longest = std::max(longest, column.data ? TableEdit::GetText(*column.data, table.GetValue(*column.data, row)).size() : DataTable::NameOf(row).size());
        }
        const float beside = isPicture ? static_cast<float>(thumbnail) : column.data && column.data->type == Type::Color ? font * 1.6f : 0.0f;
        const float text = std::max(static_cast<float>(longest) * letter + beside, static_cast<float>(column.label.size()) * letter * 0.95f);
        column.width = static_cast<int>(std::clamp(text + 20.0f, font * 3.0f, font * 17.0f));
    }

    // The part that fits, with the selected cell in it if that has just moved. The name always shows.
    const glm::ivec2 room = view.size.x > 0 ? view.size : glm::ivec2(m_windowManager->GetSize());
    const int fits = std::max((room.y - headHeight) / rowHeight, 1);
    const int selected = static_cast<int>(std::find_if(columns.begin(), columns.end(), [&](const Column &column) { return column.name == view.column; }) - columns.begin());
    const int last = static_cast<int>(columns.size()) - 1;
    const auto widthTo = [&](int first, int end)
    {
        int width = columns[0].width;
        for (int i = first; i <= end; ++i)
        {
            width += columns[static_cast<size_t>(i)].width;
        }
        return width;
    };
    if (view.follows)
    {
        view.firstRow = std::clamp(view.firstRow, view.rowPlace - fits + 1, view.rowPlace);
        view.firstColumn = selected == 0 ? view.firstColumn : std::min(view.firstColumn, selected - 1);
        while (selected > 0 && view.firstColumn + 1 < selected && widthTo(view.firstColumn + 1, selected) > room.x)
        {
            ++view.firstColumn;
        }
        view.follows = false;
    }
    view.firstRow = std::clamp(view.firstRow, 0, std::max(count - fits, 0));
    view.firstColumn = std::clamp(view.firstColumn, 0, std::max(last - 1, 0));
    while (view.firstColumn > 0 && widthTo(view.firstColumn, last) <= room.x)
    {
        --view.firstColumn; // No room is left empty while there is more to show.
    }

    std::vector<Column> shown{columns.front()};
    int width = columns.front().width;
    int after = 0;
    for (int i = view.firstColumn + 1; i <= last; ++i)
    {
        const Column &column = columns[static_cast<size_t>(i)];
        after += width + column.width > room.x ? 1 : 0;
        if (width < room.x)
        {
            // Cut where the sheet ends: the page would find a click on what is beside it in here.
            shown.push_back(column);
            shown.back().width = std::min(column.width, room.x - width);
            width += shown.back().width;
        }
    }

    sol::table head = lua.create_table();
    for (const Column &column : shown)
    {
        head.add(lua.create_table_with("label", column.label, "width", column.width, "on", column.name == view.column));
    }
    sol::table lines = lua.create_table();
    const int partly = (room.y - headHeight) % rowHeight > 0 ? 1 : 0;
    for (int i = view.firstRow; i < std::min(view.firstRow + fits + partly, count); ++i)
    {
        const YAML::Node &row = rows[static_cast<size_t>(i)];
        const std::string name = DataTable::NameOf(row);
        sol::table line = lua.create_table();
        for (const Column &column : shown)
        {
            const bool applies = !column.data || table.Applies(*column.data, row);
            const YAML::Node value = column.data ? table.GetValue(*column.data, row) : YAML::Node(name);
            const auto mistake = mistakes.find({name, column.name});
            const bool isMissing = mistake != mistakes.end() && IsMissing(mistake->second);
            std::string text = !column.data ? name : isMissing ? "missing" : TableEdit::GetText(*column.data, value);
            std::string image;
            if (column.data && column.data->type == Type::Boolean && !text.empty() && mistake == mistakes.end())
            {
                text = text == "true" ? "yes" : "no";
            }
            if (column.data && column.data->type == Type::Picture)
            {
                image = m_thumbnails.Get(conf.GetResources(), value, static_cast<int>(static_cast<float>(thumbnail) * view.pixelRatio));
                text = image.empty() ? text : "";
            }
            // What the row leaves to its column looks paler.
            const bool isDefault = column.data && applies && !isMissing && !static_cast<const YAML::Node &>(row)[column.name].IsDefined();
            const bool isOn = i == view.rowPlace && column.name == view.column;
            line.add(lua.create_table_with("at", std::to_string(i) + ":" + column.name, "width", column.width, "text", text, "image", image,
                                           "color", column.data && column.data->type == Type::Color && mistake == mistakes.end() ? text : std::string(),
                                           "look", std::string(isOn ? " picked" : "") + (mistake != mistakes.end() ? " wrong" : "") + (!applies ? " unused" : isDefault ? " default" : ""),
                                           "on", isOn));
        }
        const int left = room.y - headHeight - (i - view.firstRow) * rowHeight;
        lines.add(lua.create_table_with("cells", line, "on", i == view.rowPlace, "height", std::clamp(left, 1, rowHeight)));
    }
    state->SetValue("data.tables.columns", head);
    state->SetValue("data.tables.rows", lines);
    state->SetValue("data.tables.count", count);
    state->SetValue("data.tables.width", width);
    state->SetValue("data.tables.rowHeight", rowHeight);
    state->SetValue("data.tables.headHeight", headHeight);
    state->SetValue("data.tables.thumbnail", thumbnail);
    state->SetValue("data.tables.above", view.firstRow);
    state->SetValue("data.tables.below", std::max(count - view.firstRow - fits, 0));
    state->SetValue("data.tables.before", view.firstColumn);
    state->SetValue("data.tables.after", after);
}
