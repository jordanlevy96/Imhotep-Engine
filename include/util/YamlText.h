/** @file YamlText.h Writes changed data into YAML text without disturbing the rest of the file. */
#pragma once

#include <yaml-cpp/yaml.h>
#include <optional>
#include <string>

/**
 * yaml-cpp drops comments and layout when it reads a file, so writing its data back loses them.
 * This compares the data with the text it came from and rewrites only the lines that differ.
 */
namespace YamlText
{
    /// Whether two trees hold the same data: map order, quotes and layout don't count, scalars compare as text.
    bool SameData(const YAML::Node &a, const YAML::Node &b);

    /**
     * Returns source changed to hold the data in wanted, or empty when that can't be done (for example when a
     * change breaks up anchors and aliases). The result has been read back and holds exactly that data.
     *
     * A comment goes with the entry it is on or right above, also when that entry moves; if the entry is removed,
     * so is the comment. Comments set apart by a blank line stay. List entries are recognized by their name, type
     * or effect field, or by what they contain.
     */
    std::optional<std::string> Update(const std::string &source, const YAML::Node &wanted);
}
