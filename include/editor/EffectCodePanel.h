/** @file EffectCodePanel.h The shader panel: the code of a screen effect under the scene view, to read and to change. */
#pragma once

#include "editor/CodeBox.h"
#include "util/ResourceFolders.h"

#include <glm/glm.hpp>

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class HTMLRendererMT;
class LuaUIState;
class WindowManager;

/**
 * @brief Keeps the code of effects that are open, and shows one of them in the page (`data.code`)
 *
 * What is typed becomes a draft (SourceText) a moment after the last key, so the picture and the controls follow while
 * the file stays as it is until Save(). It also looks at the files on disk twice a second, for changes from elsewhere,
 * such as another code editor.
 *
 * @note Main thread only. Attach() comes first.
 */
class EffectCodePanel
{
public:
    /// The rest of the editor
    struct Host
    {
        std::function<ResourceFolders()> getResources; ///< Of the open game, which changes with the scene
        std::shared_ptr<LuaUIState> state;
        std::function<std::vector<std::string>()> getEffects; ///< Names in the scene's list, whose files are watched
        std::function<std::string(const std::string &effect)> getError;
        /// The code of an effect is another one now. Without a name: that of a file that any effect may include.
        std::function<void(const std::string &effect)> changed;
    };

    /// Lua path that Editor uses as the focused field while the cursor is in the code
    static constexpr const char *Field = "data.code";

    void Attach(Host host);

    /// Forgets every open file, its unsaved changes and the host.
    void Close();

    /// Shows an effect's code when the panel is open. Empty for none.
    void Show(const std::string &effect);

    /// Runs every frame: hands on what was typed, looks for changed files, and follows the page's size.
    void Update();

    /// Draws the panel again, such as after the graphics driver found a mistake.
    void Refresh();

    bool Key(const std::string &key, int mods);
    void Type(const std::string &text);
    void Press(const glm::vec2 &at, bool extend); ///< Window units, as are the next ones
    void Drag(const glm::vec2 &at);
    bool Scroll(const glm::vec2 &at, const glm::vec2 &offset); ///< False if the mouse is not over the code
    void GoTo(int line);

    bool Save();
    void Discard();
    /// Takes the file as someone else saved it, instead of what is typed here.
    void TakeFile();
    void OpenOutside();

    /// Effects whose code has unsaved changes
    std::vector<std::string> GetUnsaved() const;
    /// Those of them that the open scene uses
    std::vector<std::string> GetUnsavedInScene() const;
    /// False if one of them can't be written. That one shows then, with the reason.
    bool SaveAll();

    /// Whether the panel is on the page and has something in it
    bool IsShown() const;

private:
    struct File
    {
        std::string effect;
        CodeBox box;
        std::string saved;        ///< As on disk, without carriage returns
        std::string handedOn;     ///< What the picture shows
        std::string outside;      ///< Another version on disk while this one has unsaved changes
        bool hasOutside = false;
        bool windowsLines = false;
        std::string message;      ///< About saving or opening it

        bool IsUnsaved() const { return box.GetText() != saved; }
    };
    /// When and how large a file was. Another one means that someone saved it.
    using Stamp = std::pair<std::filesystem::file_time_type, std::uintmax_t>;

    File *GetShown();
    std::string PathOf(const std::string &effect) const;
    static std::optional<Stamp> Look(const std::string &path);
    void HandOn(const std::string &path, File &file);
    void WatchFiles();
    void OnSavedElsewhere(const std::string &path, const std::string &effect);
    bool Write(const std::string &path, File &file);
    /// Rows and columns that fit, from what the page has drawn. True if that changed.
    bool Measure();
    int GetAreaHeight(); ///< Of the code on the page, from the height that the panel was dragged to
    std::pair<int, int> CellAt(const glm::vec2 &at) const; ///< Row and column
    void ShowNotes(const File &file);

    Host m_host;
    std::map<std::string, File> m_files; ///< Open ones, by path: a game can have its own version of an effect
    std::string m_shown;                 ///< Path of one of them, or empty
    std::map<std::string, Stamp> m_stamps; ///< By path
    std::chrono::steady_clock::time_point m_lastTyped;
    std::chrono::steady_clock::time_point m_lastLook;
    bool m_waiting = false; ///< Something typed is not in the picture yet
    std::vector<std::pair<std::string, std::string>> m_words; ///< What words of the code mean

    glm::vec2 m_corner{0.0f}; ///< Of the code, in window units
    glm::vec2 m_size{0.0f};
    glm::vec2 m_scrolled{0.0f}; ///< Parts of a column and a row still to scroll
    float m_columnWidth = 8.0f;
    int m_rowHeight = 18;
    int m_areaHeight = 0;
    std::chrono::steady_clock::time_point m_lastPress;
    std::pair<int, int> m_lastCell{-1, -1};
};
