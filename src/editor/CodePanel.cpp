/** @file CodePanel.cpp Files, drafts, mouse and page of the code under the view. */
#include "editor/CodePanel.h"
#include "editor/CodeLanguage.h"

#include "controllers/ScriptManager.h"
#include "controllers/WindowManager.h"
#include "systems/HTMLRendererMT.h"
#include "systems/LuaUIState.h"
#include "util/InputEvent.h"
#include "util/Logger.h"
#include "util/OpenInCodeEditor.h"
#include "util/SourceText.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>

namespace
{
    using Clock = std::chrono::steady_clock;
    constexpr auto kPause = std::chrono::milliseconds(150);     ///< After the last key, before the picture changes
    constexpr auto kLookEvery = std::chrono::milliseconds(500); ///< At the files on disk
    constexpr auto kDoubleClick = std::chrono::milliseconds(400);
    constexpr size_t kMostNotes = 3;
    constexpr float kNumberStep = 3.0f; ///< Of the mouse, for each step of a number that is dragged
    constexpr int kRulerColumns = 50; ///< Letters of .code-ruler in editor.html

    std::string WithoutReturns(std::string text)
    {
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
        return text;
    }

    /// The line, from 1, where @p what first shows, or the first line
    int LineOf(const std::string &text, const std::string &what)
    {
        const size_t at = text.find(what);
        return at == std::string::npos ? 1 : static_cast<int>(std::count(text.begin(), text.begin() + static_cast<long>(at), '\n')) + 1;
    }

    /// @param dashes Whether a - is a part of words
    bool HasWord(const std::string &line, const std::string &word, bool dashes)
    {
        const auto isPart = [dashes](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || (dashes && c == '-'); };
        for (size_t at = line.find(word); at != std::string::npos; at = line.find(word, at + 1))
        {
            const size_t end = at + word.size();
            if ((at == 0 || !isPart(line[at - 1])) && (end == line.size() || !isPart(line[end])))
            {
                return true;
            }
        }
        return false;
    }
}

void CodePanel::Attach(Host host)
{
    m_host = std::move(host);
}

const CodePanel::Notes &CodePanel::GetNotes(const std::string &file)
{
    const auto [known, first] = m_notes.try_emplace(file);
    if (first && !file.empty())
    {
        try
        {
            for (const auto &word : YAML::LoadFile(m_host.getResources().Find(file)))
            {
                known->second.emplace_back(word.first.as<std::string>(), word.second.as<std::string>());
            }
        }
        catch (const YAML::Exception &error)
        {
            LOG_WARNING("[CodePanel] No notes from {}: {}", file, error.what());
        }
    }
    return known->second;
}

void CodePanel::Close()
{
    for (const auto &[path, file] : m_files)
    {
        SourceText::ClearDraft(path);
    }
    m_files.clear();
    m_stamps.clear();
    m_tabs.clear();
    m_path.clear();
    m_waiting = false;
    m_host = {}; // The page's Lua state goes away next.
}

std::optional<CodePanel::Stamp> CodePanel::Look(const std::string &path)
{
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path, error);
    const auto size = error ? 0 : std::filesystem::file_size(path, error);
    // Some code editors empty a file, or take it away, for a moment while they save.
    return error || size == 0 ? std::nullopt : std::make_optional(Stamp{time, size});
}

CodePanel::File *CodePanel::GetShown()
{
    const auto file = m_files.find(m_path);
    return file != m_files.end() ? &file->second : nullptr;
}

const CodePanel::File *CodePanel::GetShown() const
{
    const auto file = m_files.find(m_path);
    return file != m_files.end() ? &file->second : nullptr;
}

bool CodePanel::IsShown() const
{
    return m_host.state && GetShown() && m_host.isWanted();
}

bool CodePanel::CanStep(bool redo) const
{
    return std::any_of(m_tabs.begin(), m_tabs.end(), [&](const Tab &tab)
    {
        const auto file = m_files.find(tab.path);
        return file != m_files.end() && (redo ? file->second.box.CanRedo() : file->second.box.CanUndo());
    });
}

void CodePanel::Open(const std::string &path)
{
    try
    {
        const std::string text = SourceText::Read(path);
        const CodeLanguage &language = CodeLanguage::Of(path);
        File file;
        file.windowsLines = text.find("\r\n") != std::string::npos;
        file.saved = file.handedOn = WithoutReturns(text);
        file.box = CodeBox(file.saved, language.colors);
        file.box.SetHabits(language.comment, language.commentEnd, language.indent);
        file.box.SetSize(12, 100); // About what fits, until the page has drawn it.
        file.box.GoTo(LineOf(file.saved, language.start)); // What comes before is much the same in every file.
        m_files.emplace(path, std::move(file));
        if (const auto stamp = Look(path))
        {
            m_stamps[path] = *stamp;
        }
    }
    catch (const std::exception &)
    {
        m_path.clear(); // The controls say that the file is missing.
    }
}

void CodePanel::Show(const std::vector<Tab> &tabs, const std::string &saveNote)
{
    m_tabs = tabs;
    m_saveNote = saveNote;
    const bool stays = std::any_of(tabs.begin(), tabs.end(), [this](const Tab &tab) { return tab.path == m_path; });
    if (!stays)
    {
        m_path = tabs.empty() ? std::string() : tabs.front().path;
    }
    if (!m_path.empty() && m_files.count(m_path) == 0 && m_host.isWanted())
    {
        Open(m_path);
    }
    Refresh();
}

void CodePanel::ShowTab(const std::string &path)
{
    if (File *file = GetShown())
    {
        HandOn(m_path, *file); // What was typed a moment ago is not lost on the way.
    }
    m_path = path;
    Show(m_tabs, m_saveNote);
}

void CodePanel::HandOn(const std::string &path, File &file)
{
    m_waiting = false;
    if (file.handedOn == file.box.GetText())
    {
        return;
    }
    file.handedOn = file.box.GetText();
    if (file.IsUnsaved())
    {
        SourceText::SetDraft(path, file.handedOn);
    }
    else
    {
        SourceText::ClearDraft(path);
    }
    m_host.changed(path);
}

void CodePanel::Update()
{
    const auto now = Clock::now();
    if (m_waiting && now - m_lastTyped >= kPause)
    {
        if (File *file = GetShown())
        {
            HandOn(m_path, *file);
            Refresh();
        }
        m_waiting = false;
    }
    if (now - m_lastLook >= kLookEvery)
    {
        m_lastLook = now;
        WatchFiles();
    }
    // The page can get and lose its room for code in many ways.
    const bool shown = IsShown();
    if (m_host.state && m_host.state->GetValue("data.code.shown").as<bool>() != shown)
    {
        m_areaHeight = 0;
        Refresh();
    }
    if (shown && (Measure() || GetAreaHeight() != m_areaHeight))
    {
        Refresh();
    }
}

void CodePanel::WatchFiles()
{
    std::vector<std::string> changed;
    const auto isNew = [this](const std::string &path)
    {
        const auto stamp = Look(path);
        if (!stamp)
        {
            return false;
        }
        const auto [known, first] = m_stamps.try_emplace(path, *stamp);
        const bool other = !first && known->second != *stamp;
        known->second = *stamp;
        return other;
    };
    std::vector<std::string> watched = m_host.getWatched();
    for (const auto &[path, file] : m_files)
    {
        watched.push_back(path);
    }
    std::sort(watched.begin(), watched.end());
    watched.erase(std::unique(watched.begin(), watched.end()), watched.end());
    std::copy_if(watched.begin(), watched.end(), std::back_inserter(changed), isNew);
    for (const auto &path : changed)
    {
        OnSavedElsewhere(path);
    }
    if (!changed.empty())
    {
        Refresh();
    }
}

void CodePanel::OnSavedElsewhere(const std::string &path)
{
    const auto open = m_files.find(path);
    if (open == m_files.end())
    {
        m_host.changed(path);
        return;
    }
    File &file = open->second;
    std::ifstream stream(path, std::ios::binary);
    const std::string text = WithoutReturns({std::istreambuf_iterator<char>(stream), {}});
    if (!stream || text == file.saved)
    {
        return;
    }
    if (file.IsUnsaved())
    {
        file.outside = text;
        file.hasOutside = true;
        return;
    }
    file.saved = text;
    file.box.Replace(text);
    file.message.clear();
    HandOn(path, file);
}

void CodePanel::TakeFile()
{
    if (File *file = GetShown(); file && file->hasOutside)
    {
        file->saved = file->outside;
        file->hasOutside = false;
        file->box.Replace(file->saved);
        HandOn(m_path, *file);
        Refresh();
    }
}

bool CodePanel::Write(const std::string &path, File &file)
{
    HandOn(path, file);
    std::string text = file.box.GetText();
    if (file.windowsLines)
    {
        for (size_t at = text.find('\n'); at != std::string::npos; at = text.find('\n', at + 2))
        {
            text.insert(at, 1, '\r');
        }
    }
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << text;
    stream.close();
    if (!stream)
    {
        file.message = "Can't write " + path;
        return false;
    }
    file.saved = file.box.GetText();
    file.hasOutside = false;
    file.message.clear();
    SourceText::ClearDraft(path);
    if (const auto stamp = Look(path))
    {
        m_stamps[path] = *stamp;
    }
    return true;
}

bool CodePanel::Save()
{
    for (const auto &tab : m_tabs)
    {
        const auto file = m_files.find(tab.path);
        if (file != m_files.end() && file->second.IsUnsaved() && !Write(tab.path, file->second))
        {
            m_path = tab.path;
            Refresh();
            return false;
        }
    }
    Refresh();
    return true;
}

bool CodePanel::SaveAll()
{
    for (auto &[path, file] : m_files)
    {
        if (file.IsUnsaved() && !Write(path, file))
        {
            m_path = path;
            Refresh();
            return false;
        }
    }
    Refresh();
    return true;
}

void CodePanel::Discard()
{
    if (File *file = GetShown())
    {
        if (file->hasOutside)
        {
            TakeFile();
            return;
        }
        file->box.Replace(file->saved); // Undo brings it back.
        HandOn(m_path, *file);
        Refresh();
    }
}

void CodePanel::OpenOutside()
{
    if (File *file = GetShown(); file && Save())
    {
        file->message = OpenInCodeEditor(m_path);
        Refresh();
    }
}

std::vector<std::string> CodePanel::GetUnsaved() const
{
    std::vector<std::string> names;
    for (const auto &[path, file] : m_files)
    {
        if (file.IsUnsaved())
        {
            names.push_back(std::filesystem::path(path).filename().generic_string());
        }
    }
    return names;
}

std::vector<std::string> CodePanel::GetUnsavedWatched() const
{
    std::vector<std::string> names;
    for (const auto &path : m_host.getWatched())
    {
        const auto file = m_files.find(path);
        if (file != m_files.end() && file->second.IsUnsaved())
        {
            names.push_back(std::filesystem::path(path).filename().generic_string());
        }
    }
    return names;
}

bool CodePanel::Key(const std::string &key, int mods)
{
    File *file = GetShown();
    if (!file)
    {
        return false;
    }
    const bool command = (mods & (InputMods::Control | InputMods::Super)) != 0;
    if (key == "S" && command)
    {
        Save();
        return true;
    }
    const CodeBox::Clipboard clipboard{[] { return WindowManager::GetInstance().GetClipboardText(); },
                                       [](const std::string &text) { WindowManager::GetInstance().SetClipboardText(text); }};
    const std::string before = file->box.GetText();
    if (!file->box.Key(key, mods, clipboard))
    {
        return false;
    }
    if (file->box.GetText() != before)
    {
        m_waiting = true;
        m_lastTyped = Clock::now();
    }
    Refresh();
    return true;
}

void CodePanel::Type(const std::string &text)
{
    if (File *file = GetShown())
    {
        file->box.Insert(text);
        m_waiting = true;
        m_lastTyped = Clock::now();
        Refresh();
    }
}

std::pair<int, int> CodePanel::CellAt(const glm::vec2 &at) const
{
    const glm::vec2 inside = at - m_corner;
    return {static_cast<int>(std::floor(inside.y / static_cast<float>(m_rowHeight))),
            static_cast<int>(std::floor(inside.x / m_columnWidth + 0.5f)) - CodeBox::Gutter};
}

void CodePanel::Press(const glm::vec2 &at, bool extend)
{
    File *file = GetShown();
    if (!file)
    {
        return;
    }
    const auto cell = CellAt(at);
    file->box.Press(cell.first, cell.second, extend);
    const auto now = Clock::now();
    if (cell == m_lastCell && now - m_lastPress < kDoubleClick)
    {
        file->box.SelectWord();
    }
    m_lastCell = cell;
    m_lastPress = now;
    Refresh();
}

bool CodePanel::PressNumber(const glm::vec2 &at)
{
    File *file = GetShown();
    const auto cell = CellAt(at);
    if (!file || !file->box.GrabNumber(cell.first, cell.second))
    {
        return false;
    }
    m_numberStart = at.x;
    Refresh();
    return true;
}

void CodePanel::Release()
{
    if (File *file = GetShown())
    {
        file->box.DropNumber();
    }
}

void CodePanel::Drag(const glm::vec2 &at)
{
    File *file = GetShown();
    if (file && file->box.HoldsNumber())
    {
        file->box.TurnNumber(static_cast<int>((at.x - m_numberStart) / kNumberStep));
        m_waiting = true;
        m_lastTyped = Clock::now() - kPause; // The picture follows at once.
        Refresh();
        return;
    }
    if (file && CellAt(at) != m_lastCell)
    {
        m_lastCell = CellAt(at);
        file->box.Drag(m_lastCell.first, m_lastCell.second);
        Refresh();
    }
}

bool CodePanel::Scroll(const glm::vec2 &at, const glm::vec2 &offset)
{
    File *file = GetShown();
    const glm::vec2 inside = at - m_corner;
    if (!file || !IsShown() || inside.x < 0.0f || inside.y < 0.0f || inside.x >= m_size.x || inside.y >= m_size.y)
    {
        return false;
    }
    // Trackpads send many small steps; whole rows come out of their sum.
    m_scrolled -= offset * 2.0f;
    const glm::ivec2 whole(m_scrolled);
    m_scrolled -= glm::vec2(whole);
    if (whole != glm::ivec2(0))
    {
        file->box.Scroll(whole.y, whole.x);
        Refresh();
    }
    return true;
}

void CodePanel::GoTo(int line)
{
    if (File *file = GetShown())
    {
        file->box.GoTo(line);
        Refresh();
    }
}

std::string CodePanel::GetText(const std::string &path)
{
    if (m_files.count(path) == 0)
    {
        Open(path);
    }
    const auto file = m_files.find(path);
    return file != m_files.end() ? file->second.box.GetText() : std::string();
}

void CodePanel::PointAt(const std::string &path, int line)
{
    GetText(path); // Opens it.
    if (const auto file = m_files.find(path); file != m_files.end())
    {
        file->second.box.PointAt(line);
        Refresh();
    }
}

void CodePanel::Edit(const std::string &path, const std::string &text, int line)
{
    if (GetText(path) == text || m_files.count(path) == 0)
    {
        return;
    }
    if (path != m_path)
    {
        ShowTab(path);
    }
    File &file = m_files.at(path);
    const bool goesOn = std::find(m_stepFiles.begin(), m_stepFiles.end(), path) != m_stepFiles.end();
    file.box.Replace(text, goesOn);
    file.box.PointAt(line);
    if (!goesOn)
    {
        m_stepFiles.push_back(path);
    }
    HandOn(path, file);
    Refresh();
}

void CodePanel::EditAll(const std::map<std::string, std::string> &texts, const std::string &shown)
{
    const CodeBox::Moment together;
    for (const auto &[path, text] : texts)
    {
        if (path != shown)
        {
            Edit(path, text, 1);
        }
    }
    if (const auto last = texts.find(shown); last != texts.end())
    {
        Edit(shown, last->second, 1);
    }
}

void CodePanel::StepLast(bool redo)
{
    std::vector<std::string> last;
    std::uint64_t latest = 1; // 0 is for no step.
    for (const auto &tab : m_tabs)
    {
        const auto file = m_files.find(tab.path);
        const std::uint64_t time = file != m_files.end() ? file->second.box.GetStepTime(redo) : 0;
        if (time > latest)
        {
            last.clear();
            latest = time;
        }
        if (time == latest)
        {
            last.push_back(tab.path);
        }
    }
    if (last.empty())
    {
        return;
    }
    if (std::find(last.begin(), last.end(), m_path) == last.end())
    {
        ShowTab(last.front());
    }
    StartStep();
    const CodeBox::Moment together; // The way back is one step too.
    for (const auto &path : last)
    {
        File &file = m_files.at(path);
        file.box.Key(redo ? "Y" : "Z", InputMods::Control, {});
        file.box.PointAt(file.box.GetCursorLine());
        HandOn(path, file);
    }
    Refresh();
}

int CodePanel::GetAreaHeight()
{
    LuaUIState &state = *m_host.state;
    const float font = state.GetValue("data.fontSize").as<float>();
    const float panel = std::min(state.GetValue("data.layout.codeHeight").as<float>(),
                                 state.GetValue("data.layout.maxCodeHeight").as<float>());
    const File *file = GetShown();
    const float bars = file && file->hasOutside ? 2.0f : 1.0f;
    constexpr float notes = 3.5f; // Three lines
    return static_cast<int>(std::max(panel - font * (bars * 2.0f + notes) - 10.0f, font * 2.0f));
}

bool CodePanel::Measure()
{
    const HTMLRendererMT &page = HTMLRendererMT::GetInstance();
    const float ratio = page.GetPixelRatio();
    int x = 0, y = 0, width = 0, height = 0;
    float column = m_columnWidth;
    if (page.TryFindInteractiveElementBoundsByHandler("click", "measureCode", x, y, width, height) && width > 0)
    {
        column = static_cast<float>(width) / ratio / static_cast<float>(kRulerColumns);
    }
    if (!page.TryFindInteractiveElementBoundsByHandler("mousedown", "pressCode($event)", x, y, width, height))
    {
        return false;
    }
    const glm::vec2 corner = glm::vec2(x, y) / ratio;
    const glm::vec2 size = glm::vec2(width, height) / ratio;
    const bool other = column != m_columnWidth || corner != m_corner || size != m_size;
    m_columnWidth = column;
    m_corner = corner;
    m_size = size;
    return other;
}

void CodePanel::Refresh()
{
    if (!m_host.state)
    {
        return;
    }
    LuaUIState &state = *m_host.state;
    File *file = GetShown();
    state.SetValue("data.code.shown", IsShown());
    state.MarkDirty();
    if (!IsShown())
    {
        return;
    }

    // Sizes in whole pixels, so that the rows line up with the mouse.
    const float font = state.GetValue("data.fontSize").as<float>();
    const int codeFont = static_cast<int>(std::lround(font * 0.75f));
    m_rowHeight = static_cast<int>(std::ceil(static_cast<float>(codeFont) * 1.45f));
    m_areaHeight = GetAreaHeight();
    state.SetValue("data.code.fontSize", codeFont);
    state.SetValue("data.code.barHeight", static_cast<int>(font * 2.0f));
    state.SetValue("data.code.areaHeight", m_areaHeight);
    if (m_size.y > 0.0f)
    {
        file->box.SetSize(static_cast<int>(m_size.y) / m_rowHeight,
                          static_cast<int>(m_size.x / m_columnWidth) - CodeBox::Gutter);
    }

    std::map<int, std::string> marks;
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    sol::table mistakes = lua.create_table();
    for (const auto &mistake : m_host.getMistakes(m_path))
    {
        // The first one on a line causes the others.
        if (marks.emplace(mistake.line, mistake.text).second && mistakes.size() < kMostNotes)
        {
            mistakes.add(lua.create_table_with("line", mistake.line, "text", mistake.text));
        }
    }
    bool unsaved = false;
    sol::table tabs = lua.create_table();
    for (const auto &tab : m_tabs)
    {
        const auto other = m_files.find(tab.path);
        const bool changed = other != m_files.end() && other->second.IsUnsaved();
        unsaved = unsaved || changed;
        tabs.add(lua.create_table_with("path", tab.path, "label", tab.label, "on", tab.path == m_path, "unsaved", changed,
                                       "wrong", !m_host.getMistakes(tab.path).empty()));
    }
    state.SetValue("data.code.tabs", tabs);
    state.SetValue("data.code.mistakes", mistakes);
    state.SetValue("data.code.html",
                   file->box.ToHtml(marks, state.GetValue("data.focusedField").as<std::string>() == Field, m_columnWidth,
                                    m_rowHeight));
    state.SetValue("data.code.file", std::filesystem::path(m_path).filename().generic_string());
    state.SetValue("data.code.unsaved", unsaved);
    state.SetValue("data.code.changed", file->IsUnsaved());
    state.SetValue("data.code.saveNote", m_saveNote);
    state.SetValue("data.code.outside", file->hasOutside);
    state.SetValue("data.code.message", file->message);
    ShowNotes(*file);
}

void CodePanel::ShowNotes(const File &file)
{
    const CodeLanguage &language = CodeLanguage::Of(m_path);
    const std::string whole = file.box.GetLine(file.box.GetCursorLine());
    // Words in a comment are plain English, except in the braces of a setting.
    const size_t comment = whole.find(language.comment);
    const bool isSetting = comment != std::string::npos && whole.find('{', comment) != std::string::npos;
    const std::string line = isSetting ? whole : whole.substr(0, comment);

    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    sol::table notes = lua.create_table();
    for (const auto &[word, meaning] : GetNotes(language.notes))
    {
        if (notes.size() < kMostNotes && (word[0] == '#' ? line.rfind(word, 0) == 0 : HasWord(line, word, language.dashes)))
        {
            notes.add(lua.create_table_with("word", word, "meaning", meaning));
        }
    }
    m_host.state->SetValue("data.code.hasNotes", !language.notes.empty());
    m_host.state->SetValue("data.code.line", file.box.GetCursorLine());
    m_host.state->SetValue("data.code.notes", notes);
}
