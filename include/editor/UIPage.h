/** @file UIPage.h A game's UI page while it is edited: its files, the values it shows, and which screen of it. */
#pragma once

#include "editor/PageCode.h"
#include "editor/PageSource.h"
#include "editor/SettingControl.h"
#include "systems/TemplateParser.h"
#include "util/CodeMistake.h"

#include <sol/sol.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class LuaUIState;

/**
 * @brief Makes a page's HTML the way a game does, from its three files, as they are on disk or in the editor (SourceText)
 *
 * No game runs: the values are those that the state file starts with, and can be changed here to see the page with
 * others. That changes no file. Draws nothing, so it needs no window. Main thread only.
 */
class UIPage
{
public:
    struct Files
    {
        std::string html;
        std::string css;
        std::string lua;
    };

    /// A part of the page that shows or not, such as a menu: an element with a v-if that is in no other one.
    struct Screen
    {
        std::string name; ///< The comment before it, or else its id or class
        int line = 0;     ///< In the HTML file
        bool shown = false;
    };

    UIPage();
    ~UIPage();

    /// Reads the files. Changed values of another page are gone.
    void Open(const Files &files);
    void Close();
    bool IsOpen() const { return !m_files.html.empty(); }
    const Files &GetFiles() const { return m_files; }
    bool HasFile(const std::string &path) const;

    /// Reads the files again and keeps the changed values.
    void Reload();

    /// The page with its values filled in. While a file can't be used as it is, this is the last one that could.
    const std::string &GetHTML() const { return m_html; }
    bool IsBehind() const { return m_behind; }
    /// The code that GetHTML() was made from. Null before the first page that could be used.
    std::shared_ptr<const PageCode> GetCode() const { return m_code; }
    /// Where in that HTML an element's tag starts, from the mark on it (TemplateParser::MarkSources)
    using Places = std::function<size_t(size_t mark)>;
    Places GetPlaces() const;
    /// What is wrong in one of the files, by line. Not everything keeps the page from showing.
    std::vector<CodeMistake> GetMistakes(const std::string &path) const;

    std::vector<Screen> GetScreens() const;
    /// Changes as few values as it can so that this screen shows, and as little else as possible. False if none do.
    bool ShowScreen(size_t index);

    /// Values that the page uses, except for lists. `authored` marks those that are changed here.
    std::vector<EditorSetting> GetValues() const;
    /// With no value, goes back to the one from the state file. False with an error for text that isn't a number.
    bool SetValue(const std::string &key, const std::optional<std::string> &value, std::string &error);

private:
    struct Condition
    {
        std::string text;
        int layer = 0; ///< z-index
        Screen screen;
    };

    void ReadState(const std::string &text);
    void CheckLua(const PageSource &page);
    void FindConditions();
    void Render();
    sol::table GetData() const;
    /// Names in the data that a piece of Lua uses, with or without `data.` in front
    std::vector<std::string> NamesIn(const std::string &expression) const;
    /// A value of the data by its path, such as `score` or `player.name`
    sol::object Get(const sol::table &data, const std::string &path) const;
    void Set(const std::string &path, const sol::object &value);

    Files m_files;
    std::string m_stateText;                      ///< What m_state was made from
    std::shared_ptr<LuaUIState> m_state;
    sol::table m_start;                           ///< The data as the state file has it
    std::map<std::string, sol::object> m_changed; ///< Values that are changed here, by path
    TemplateParser m_parser;
    PageSource m_page;                            ///< The last whole one, which shows
    std::string m_style;
    std::shared_ptr<const PageCode> m_code;
    std::shared_ptr<const std::string> m_template; ///< The HTML with the CSS put in
    std::vector<Condition> m_conditions;
    std::map<std::string, std::vector<CodeMistake>> m_mistakes; ///< By path
    std::string m_html;
    bool m_behind = false;
};
