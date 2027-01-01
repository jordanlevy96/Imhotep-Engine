/** @file CodePanel.h The code under the view: the files that make what shows there, to read and to change. */
#pragma once

#include "editor/CodeBox.h"
#include "util/CodeMistake.h"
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

class LuaUIState;

/**
 * @brief Keeps source files that are open, and shows one of them in the page (`data.code`)
 *
 * What is typed becomes a draft (SourceText) a moment after the last key, so the picture and the controls follow while
 * the file stays as it is until Save(). It also looks at the files on disk twice a second, for changes from elsewhere,
 * such as another code editor. What the files are for is the Host's matter: the shader of a screen effect, or the page
 * of a game's menu. CodeLanguage has what depends on the kind of file.
 *
 * @note Main thread only. Attach() comes first.
 */
class CodePanel
{
public:
    /// The rest of the editor
    struct Host
    {
        std::function<ResourceFolders()> getResources; ///< Of the open game, which changes with the scene
        std::shared_ptr<LuaUIState> state;
        std::function<bool()> isWanted;                      ///< Whether the page has room for code now
        std::function<std::vector<std::string>()> getWatched; ///< Files that matter also while they are not open
        std::function<std::vector<CodeMistake>(const std::string &path)> getMistakes;
        std::function<void(const std::string &path)> changed; ///< The text of a file is another one now.
    };

    /// A file that can be shown
    struct Tab
    {
        std::string path;
        std::string label;
    };

    /// Lua path that Editor uses as the focused field while the cursor is in the code
    static constexpr const char *Field = "data.code";

    void Attach(Host host);

    /// Forgets every open file, its unsaved changes and the host.
    void Close();

    /**
     * @brief Offers these files, which belong together, and keeps showing the one it does if that is one of them
     * @param saveNote What saving them changes, to say while there are unsaved changes
     */
    void Show(const std::vector<Tab> &tabs, const std::string &saveNote = "");
    /// Shows one of the files offered.
    void ShowTab(const std::string &path);

    /// Runs every frame: hands on what was typed, looks for changed files, and follows the page's size.
    void Update();

    /// Draws the panel again, such as after the graphics driver found a mistake.
    void Refresh();

    bool Key(const std::string &key, int mods);
    void Type(const std::string &text);
    void Press(const glm::vec2 &at, bool extend); ///< Window units, as are the next ones
    void Drag(const glm::vec2 &at);
    /// Takes hold of the number under the mouse, which Drag() then changes until Release(). False if there is none.
    bool PressNumber(const glm::vec2 &at);
    void Release();
    bool Scroll(const glm::vec2 &at, const glm::vec2 &offset); ///< False if the mouse is not over the code
    void GoTo(int line);

    // For tools that write code, such as handles in the picture. Their changes are steps of undo like typed ones.

    /// The text of a file as it is here, typed a moment ago or not. Empty if it can't be read.
    std::string GetText(const std::string &path);
    /// Lights up a line of a file, whether or not that is the one that shows.
    void PointAt(const std::string &path, int line);
    /// The next Edit() is a new step of undo. Those after it go on with that step.
    void StartStep() { m_stepFiles.clear(); }
    /// Puts another text in a file's place, shows that file at this line, and hands the text on at once.
    void Edit(const std::string &path, const std::string &text, int line);
    /// The same for files that change together, by path, as one step of undo. Shows @p shown, if that is one of them.
    void EditAll(const std::map<std::string, std::string> &texts, const std::string &shown);
    /// Undo or redo of the last change in any of the files offered, in all that it was made in. Shows one of those.
    void StepLast(bool redo);

    /// Every file that is offered. False if one can't be written, and then shows that one with the reason.
    bool Save();
    void Discard(); ///< Only what shows
    /// Takes the file as someone else saved it, instead of what is typed here.
    void TakeFile();
    void OpenOutside();

    /// Whether StepLast() has something to do
    bool CanUndo() const { return CanStep(false); }
    bool CanRedo() const { return CanStep(true); }

    /// Names of files with unsaved changes, also of those that are not offered now
    std::vector<std::string> GetUnsaved() const;
    /// Text of every file with unsaved changes, by path
    std::map<std::string, std::string> GetDrafts() const;
    /// The same as Save() for all of them
    bool SaveAll();

    const std::string &GetPath() const { return m_path; } ///< Of the file that shows, or empty

    /// Whether the panel is on the page and has something in it
    bool IsShown() const;

private:
    struct File
    {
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
    using Notes = std::vector<std::pair<std::string, std::string>>; ///< What words mean

    File *GetShown();
    const File *GetShown() const;
    void Open(const std::string &path);
    const Notes &GetNotes(const std::string &file);
    static std::optional<Stamp> Look(const std::string &path);
    void HandOn(const std::string &path, File &file);
    /// Whether any of the files offered can go back, or forward again
    bool CanStep(bool redo) const;
    void WatchFiles();
    void OnSavedElsewhere(const std::string &path);
    bool Write(const std::string &path, File &file);
    /// Rows and columns that fit, from what the page has drawn. True if that changed.
    bool Measure();
    int GetAreaHeight(); ///< Of the code on the page, from the height that the panel was dragged to
    std::pair<int, int> CellAt(const glm::vec2 &at) const; ///< Row and column
    void ShowNotes(const File &file);

    Host m_host;
    std::map<std::string, File> m_files; ///< Open ones, by path
    std::vector<Tab> m_tabs;
    std::string m_saveNote;
    std::vector<std::string> m_stepFiles; ///< Changed by Edit() since StartStep()
    std::string m_path;                  ///< Of the file that shows, or empty
    std::map<std::string, Stamp> m_stamps; ///< By path
    std::chrono::steady_clock::time_point m_lastTyped;
    std::chrono::steady_clock::time_point m_lastLook;
    bool m_waiting = false; ///< Something typed is not in the picture yet
    std::map<std::string, Notes> m_notes; ///< By their file

    glm::vec2 m_corner{0.0f}; ///< Of the code, in window units
    glm::vec2 m_size{0.0f};
    glm::vec2 m_scrolled{0.0f}; ///< Parts of a column and a row still to scroll
    float m_columnWidth = 8.0f;
    int m_rowHeight = 18;
    int m_areaHeight = 0;
    std::chrono::steady_clock::time_point m_lastPress;
    std::pair<int, int> m_lastCell{-1, -1};
    float m_numberStart = 0.0f; ///< Where the mouse took hold of a number
};
