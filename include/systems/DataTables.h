/** @file DataTables.h A game's content as tables: what kinds of things there are, and everything about each of them. */
#pragma once

#include "util/ResourceFolders.h"

#include <glm/glm.hpp>
#include <yaml-cpp/yaml.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief A column of a data table: what one field of its rows holds
 *
 * docs/architecture/DATA_TABLES.md has the format.
 */
struct DataColumn
{
    enum class Type
    {
        Text,
        Number,
        Boolean,
        Choice,     ///< One of `options`
        Color,      ///< #rrggbb or #rrggbbaa
        Picture,    ///< A file, or a map with the fields of a Sprite component
        Reference,  ///< The name of a row in `table`
        References, ///< A list of such names
        Amounts,    ///< How many of some rows in `table`, by name
        Pair        ///< Two numbers, such as a size
    };

    std::string name;
    Type type = Type::Text;
    std::string label;
    std::string hint;
    std::string group;
    std::vector<std::pair<std::string, std::string>> options; ///< Value and label
    std::string table;                                        ///< That references go to
    std::optional<double> min;
    std::optional<double> max;
    int digits = 2;        ///< 0: whole numbers only
    bool optional = false; ///< A row may leave it out
    bool unique = false;   ///< No two rows have the same value
    YAML::Node initial;    ///< What a row that leaves it out gets, or undefined
    std::string when;      ///< Only rows with one of whenValues in this column have this one; empty: all rows
    std::vector<std::string> whenValues;
    int line = 0; ///< In the table's file, from 1

    bool IsReference() const { return type == Type::Reference || type == Type::References || type == Type::Amounts; }
    static const char *NameOf(Type type);
};

/** Something wrong in a table's file. */
struct TableMistake
{
    std::string file;
    int line = 0; ///< From 1, or 0 if unknown
    std::string table;
    std::string row;    ///< Empty when it isn't about one
    std::string column; ///< Empty when it isn't about one
    std::string text;

    /// Such as "machines, chest, capacity"
    std::string Where() const;
    /// Such as "tables/machines.yaml:12: machines, chest, capacity: is missing"
    std::string Describe() const;
};

/** One table, as its file says. */
struct DataTable
{
    static constexpr const char *Name = "name"; ///< The field that every row has, and that references use

    std::string name; ///< Of the file, without its ending
    std::string path;
    std::vector<DataColumn> columns;
    YAML::Node document; ///< The whole file; undefined if it can't be read

    const DataColumn *Find(const std::string &column) const;
    /// The rows, in the file's order. Those that aren't maps with a name are left out.
    std::vector<YAML::Node> GetRows() const;
    /// The row with this name, or an undefined node
    YAML::Node GetRow(const std::string &row) const;

    static std::string NameOf(const YAML::Node &row);
    /// Whether this kind of row has the column at all: see DataColumn::when
    bool Applies(const DataColumn &column, const YAML::Node &row) const;
    /// What the row has there, or else what the column starts with. Undefined for neither, and where it doesn't apply.
    YAML::Node GetValue(const DataColumn &column, const YAML::Node &row) const;
};

/**
 * @brief Every table of a game, read and checked together, because they refer to each other
 *
 * No OpenGL and no Lua, so tools can use it too. DataTablesLua.h hands the tables to scripts.
 */
class DataTables
{
public:
    static constexpr const char *Folder = "tables"; ///< Where they are when the game's config doesn't say
    static constexpr const char *Extension = ".yaml";

    DataTables() = default;

    /// Reads every file in this folder of the resources, through SourceText. No folder means no tables.
    static DataTables Load(const ResourceFolders &resources, const std::string &folder = Folder);

    const std::vector<DataTable> &GetAll() const { return m_tables; }
    const DataTable *Find(const std::string &name) const;
    /// Everything wrong with them, by file and line. A game must not start with any.
    const std::vector<TableMistake> &GetMistakes() const { return m_mistakes; }

    /// Rows of any table that name this row of @p table, as table and row
    std::vector<std::pair<std::string, std::string>> GetUsers(const std::string &table, const std::string &row) const;

    /// Why a row can't have this name, or empty
    static std::string FindNameMistake(const std::string &name);
    static std::optional<glm::vec4> ReadColor(const std::string &text);

private:
    std::vector<DataTable> m_tables;
    std::vector<TableMistake> m_mistakes;
};
