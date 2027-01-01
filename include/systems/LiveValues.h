/** @file LiveValues.h Reads and changes the values of an object in a running game, as text. */
#pragma once

#include <map>
#include <optional>
#include <string>

/// A value with what may be put in its place
struct LiveValue
{
    enum class Kind
    {
        Text,
        Number,
        Switch ///< "true" or "false"
    };

    std::string text;
    Kind kind = Kind::Text;

    bool operator==(const LiveValue &other) const { return text == other.text && kind == other.kind; }
    bool operator!=(const LiveValue &other) const { return !(*this == other); }
};

/**
 * @brief What an object has right now: where it is, and the fields of its Lua script
 *
 * Keys are Place and a field of the scene file's `transform` block ("transform.pos.x"), or Script and a field of the
 * script ("script.speed", "script.sunPos.y"). Of the script's tables only one level is there. Names that start with "_"
 * are the script's own business, and `controls` only describes other fields.
 *
 * @note Main thread of the game only
 */
namespace LiveValues
{
    using List = std::map<std::string, LiveValue>;

    constexpr const char *Place = "transform.";
    constexpr const char *Script = "script.";

    /// Every value of the object, or none if the game has no object of that name now
    std::optional<List> Read(const std::string &object);

    /**
     * @brief Changes one value. A number stays a number and a switch a switch; other text for them is refused.
     *
     * A script sees it the next time it reads the field. If its ready() does nothing but show what the fields say, which
     * `editorPreview = true` promises, that runs again too.
     */
    bool Set(const std::string &object, const std::string &key, const std::string &text);
}
