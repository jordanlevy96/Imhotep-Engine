/** @file TableEdit.h Changes to a game's data tables, as new text for their files, and a row as the editor's controls. */
#pragma once

#include "editor/SettingControl.h"
#include "systems/DataTables.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

/**
 * What the editor's table view does, apart from its window and its files. Every change hands back whole files, with the
 * comments and the layout of the old ones (YamlText), and leaves the tables as they are.
 *
 * A change may leave a mistake, such as a field that is still missing. DataTables finds those, for the view to show.
 */
namespace TableEdit
{
    struct Change
    {
        std::map<std::string, std::string> files; ///< New text by path. Empty when there is nothing to change.
        std::string row;                          ///< Name of the row that it was about, as it is now
        std::string error;                        ///< Why it can't be done, for the user
    };

    /**
     * @brief A row's fields as the same controls that scripts, effects and pictures have
     *
     * A key is the column's name. Parts of a column have more behind it: `size/0`, `parts/red`, `picture/picture/fps`.
     */
    std::vector<EditorSetting> GetSettings(const DataTables &tables, const DataTable &table, const std::string &row);

    /// The column that a control's key is for
    std::string ColumnOf(const std::string &key);

    /// What a cell of the sheet says. Empty for a field that the row doesn't have.
    std::string GetText(const DataColumn &column, const YAML::Node &value);

    /**
     * @brief Gives a row's field the value from its control. None takes the field out, for the column's default.
     *
     * For a list of names, the value is the name to put in, or to take out if it is there. Fields that only other kinds
     * of rows have go away with the choice that they depend on.
     */
    Change SetValue(const DataTables &tables, const DataTable &table, const std::string &row, const std::string &key,
                    const std::optional<std::string> &value);

    /// Another row right below @p after, or at the end. It is like @p like, if that isn't empty.
    Change AddRow(const DataTable &table, const std::string &after, const std::string &like = "");
    /// Not while another row refers to it
    Change RemoveRow(const DataTables &tables, const DataTable &table, const std::string &row);
    /// Up by one with -1, down with 1
    Change MoveRow(const DataTable &table, const std::string &row, int by);
    /// Every table that refers to it says the new name too.
    Change RenameRow(const DataTables &tables, const DataTable &table, const std::string &row, const std::string &name);

    /// @param of Table that a reference goes to, or a choice's options with commas between them
    Change AddColumn(const DataTables &tables, const DataTable &table, const std::string &name, DataColumn::Type type,
                     const std::string &of);

    /// The file of a table with nothing in it yet
    std::string StartTable();
}
