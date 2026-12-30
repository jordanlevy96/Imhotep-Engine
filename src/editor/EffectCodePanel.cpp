/** @file EffectCodePanel.cpp Files, drafts, mouse and page of the shader panel. */
#include "editor/EffectCodePanel.h"

#include "controllers/ScriptManager.h"
#include "controllers/WindowManager.h"
#include "systems/HTMLRendererMT.h"
#include "systems/LuaUIState.h"
#include "systems/SceneEffect.h"
#include "util/InputEvent.h"
#include "util/Logger.h"
#include "util/OpenInCodeEditor.h"
#include "util/ShaderMistakes.h"
#include "util/SourceText.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <utility>

namespace
{
    using Clock = std::chrono::steady_clock;
    constexpr auto kPause = std::chrono::milliseconds(150);     ///< After the last key, before the picture changes
    constexpr auto kLookEvery = std::chrono::milliseconds(500); ///< At the files on disk
    constexpr auto kDoubleClick = std::chrono::milliseconds(400);
    constexpr size_t kMostNotes = 3;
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

    bool HasWord(const std::string &line, const std::string &word)
    {
        const auto isPart = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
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

void EffectCodePanel::Attach(Host host)
{
    m_host = std::move(host);
    m_words.clear();
    try
    {
        for (const auto &word : YAML::LoadFile(m_host.getResources().Find("shaders/words.yaml")))
        {
            m_words.emplace_back(word.first.as<std::string>(), word.second.as<std::string>());
        }
    }
    catch (const YAML::Exception &error)
    {
        LOG_WARNING("[EffectCodePanel] No notes on shader words: {}", error.what());
    }
}

void EffectCodePanel::Close()
{
    for (const auto &[path, file] : m_files)
    {
        SourceText::ClearDraft(path);
    }
    m_files.clear();
    m_stamps.clear();
    m_shown.clear();
    m_waiting = false;
    m_host = {}; // The page's Lua state goes away next.
}

std::string EffectCodePanel::PathOf(const std::string &effect) const
{
    return SceneEffect::FileFor(m_host.getResources(), effect);
}

std::optional<EffectCodePanel::Stamp> EffectCodePanel::Look(const std::string &path)
{
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path, error);
    const auto size = error ? 0 : std::filesystem::file_size(path, error);
    // Some code editors empty a file, or take it away, for a moment while they save.
    return error || size == 0 ? std::nullopt : std::make_optional(Stamp{time, size});
}

EffectCodePanel::File *EffectCodePanel::GetShown()
{
    const auto file = m_files.find(m_shown);
    return file != m_files.end() ? &file->second : nullptr;
}

bool EffectCodePanel::IsShown() const
{
    return m_host.state && !m_shown.empty() && m_host.state->GetValue("data.code.open").as<bool>() &&
           m_host.state->GetValue("data.activeView").as<std::string>() == "scene" &&
           m_host.state->GetValue("data.inspectorTab").as<std::string>() == "effects";
}

void EffectCodePanel::Show(const std::string &effect)
{
    const std::string path = effect.empty() ? "" : PathOf(effect);
    if (path != m_shown)
    {
        const std::string before = std::exchange(m_shown, path);
        if (const auto file = m_files.find(before); file != m_files.end())
        {
            HandOn(before, file->second); // What was typed just now, before the pause was over.
        }
    }
    if (!path.empty() && m_files.count(path) == 0 && m_host.state->GetValue("data.code.open").as<bool>())
    {
        try
        {
            const std::string text = SourceText::Read(path);
            File file;
            file.effect = effect;
            file.windowsLines = text.find("\r\n") != std::string::npos;
            file.saved = file.handedOn = WithoutReturns(text);
            file.box = CodeBox(file.saved, ColorShaderCode);
            file.box.SetSize(12, 100); // About what fits, until the page has drawn it.
            file.box.GoTo(LineOf(file.saved, "void main()")); // What comes before is much the same in every file.
            m_files.emplace(path, std::move(file));
            if (const auto stamp = Look(path))
            {
                m_stamps[path] = *stamp;
            }
        }
        catch (const std::exception &)
        {
            m_shown.clear(); // The inspector says that the file is missing.
        }
    }
    Refresh();
}

void EffectCodePanel::HandOn(const std::string &path, File &file)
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
    m_host.changed(file.effect);
}

void EffectCodePanel::Update()
{
    const auto now = Clock::now();
    if (m_waiting && now - m_lastTyped >= kPause)
    {
        if (File *file = GetShown())
        {
            HandOn(m_shown, *file);
            Refresh();
        }
        m_waiting = false;
    }
    if (now - m_lastLook >= kLookEvery)
    {
        m_lastLook = now;
        WatchFiles();
    }
    if (IsShown() && (Measure() || GetAreaHeight() != m_areaHeight))
    {
        Refresh();
    }
}

void EffectCodePanel::WatchFiles()
{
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
    std::map<std::string, std::string> watched; // Effects, by path
    for (const auto &effect : m_host.getEffects())
    {
        watched.emplace(PathOf(effect), effect);
    }
    for (const auto &[path, file] : m_files)
    {
        watched.emplace(path, file.effect);
    }
    std::map<std::string, std::string> changed;
    for (const auto &[path, effect] : watched)
    {
        if (isNew(path))
        {
            changed.emplace(path, effect);
        }
    }
    bool included = false;
    const ResourceFolders resources = m_host.getResources();
    for (const std::string &folder : resources.GetFolders())
    {
        std::error_code error;
        for (const auto &entry : std::filesystem::directory_iterator(std::filesystem::path(folder) / "shaders/include", error))
        {
            included = isNew(entry.path().generic_string()) || included;
        }
    }
    for (const auto &[path, effect] : changed)
    {
        OnSavedElsewhere(path, effect);
    }
    if (included)
    {
        m_host.changed("");
    }
    if (included || !changed.empty())
    {
        Refresh();
    }
}

void EffectCodePanel::OnSavedElsewhere(const std::string &path, const std::string &effect)
{
    const auto open = m_files.find(path);
    if (open == m_files.end())
    {
        m_host.changed(effect);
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

void EffectCodePanel::TakeFile()
{
    if (File *file = GetShown(); file && file->hasOutside)
    {
        file->saved = file->outside;
        file->hasOutside = false;
        file->box.Replace(file->saved);
        HandOn(m_shown, *file);
        Refresh();
    }
}

bool EffectCodePanel::Write(const std::string &path, File &file)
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

bool EffectCodePanel::Save()
{
    File *file = GetShown();
    const bool saved = file && (!file->IsUnsaved() || Write(m_shown, *file));
    Refresh();
    return saved;
}

bool EffectCodePanel::SaveAll()
{
    for (auto &[path, file] : m_files)
    {
        if (file.IsUnsaved() && !Write(path, file))
        {
            m_shown = path;
            Refresh();
            return false;
        }
    }
    Refresh();
    return true;
}

void EffectCodePanel::Discard()
{
    if (File *file = GetShown())
    {
        if (file->hasOutside)
        {
            TakeFile();
            return;
        }
        file->box.Replace(file->saved); // Undo brings it back.
        HandOn(m_shown, *file);
        Refresh();
    }
}

void EffectCodePanel::OpenOutside()
{
    if (File *file = GetShown(); file && Save())
    {
        file->message = OpenInCodeEditor(m_shown);
        Refresh();
    }
}

std::vector<std::string> EffectCodePanel::GetUnsaved() const
{
    std::vector<std::string> effects;
    for (const auto &[path, file] : m_files)
    {
        if (file.IsUnsaved())
        {
            effects.push_back(file.effect);
        }
    }
    return effects;
}

std::vector<std::string> EffectCodePanel::GetUnsavedInScene() const
{
    std::vector<std::string> effects;
    for (const auto &effect : m_host.getEffects())
    {
        const auto file = m_files.find(PathOf(effect));
        if (file != m_files.end() && file->second.IsUnsaved())
        {
            effects.push_back(effect);
        }
    }
    return effects;
}

bool EffectCodePanel::Key(const std::string &key, int mods)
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

void EffectCodePanel::Type(const std::string &text)
{
    if (File *file = GetShown())
    {
        file->box.Insert(text);
        m_waiting = true;
        m_lastTyped = Clock::now();
        Refresh();
    }
}

std::pair<int, int> EffectCodePanel::CellAt(const glm::vec2 &at) const
{
    const glm::vec2 inside = at - m_corner;
    return {static_cast<int>(std::floor(inside.y / static_cast<float>(m_rowHeight))),
            static_cast<int>(std::floor(inside.x / m_columnWidth + 0.5f)) - CodeBox::Gutter};
}

void EffectCodePanel::Press(const glm::vec2 &at, bool extend)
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

void EffectCodePanel::Drag(const glm::vec2 &at)
{
    File *file = GetShown();
    if (file && CellAt(at) != m_lastCell)
    {
        m_lastCell = CellAt(at);
        file->box.Drag(m_lastCell.first, m_lastCell.second);
        Refresh();
    }
}

bool EffectCodePanel::Scroll(const glm::vec2 &at, const glm::vec2 &offset)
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

void EffectCodePanel::GoTo(int line)
{
    if (File *file = GetShown())
    {
        file->box.GoTo(line);
        Refresh();
    }
}

int EffectCodePanel::GetAreaHeight()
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

bool EffectCodePanel::Measure()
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

void EffectCodePanel::Refresh()
{
    if (!m_host.state)
    {
        return;
    }
    LuaUIState &state = *m_host.state;
    File *file = GetShown();
    state.SetValue("data.code.effect", file ? file->effect : std::string());
    state.MarkDirty();
    if (!file || !IsShown())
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
    for (const auto &mistake : ShaderMistake::Read(m_host.getError(file->effect)))
    {
        // The first one on a line causes the others.
        if (marks.emplace(mistake.line, mistake.text).second && mistakes.size() < kMostNotes)
        {
            mistakes.add(lua.create_table_with("line", mistake.line, "text", mistake.text));
        }
    }
    state.SetValue("data.code.mistakes", mistakes);
    state.SetValue("data.code.html",
                   file->box.ToHtml(marks, state.GetValue("data.focusedField").as<std::string>() == Field, m_columnWidth,
                                    m_rowHeight));
    state.SetValue("data.code.file", file->effect + ".shader");
    state.SetValue("data.code.unsaved", file->IsUnsaved());
    state.SetValue("data.code.outside", file->hasOutside);
    state.SetValue("data.code.message", file->message);
    ShowNotes(*file);
}

void EffectCodePanel::ShowNotes(const File &file)
{
    const std::string whole = file.box.GetLine(file.box.GetCursorLine());
    // Words in a comment are plain English, except in the braces of a setting.
    const size_t comment = whole.find("//");
    const bool isSetting = comment != std::string::npos && whole.find('{', comment) != std::string::npos;
    const std::string line = isSetting ? whole : whole.substr(0, comment);

    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    sol::table notes = lua.create_table();
    for (const auto &[word, meaning] : m_words)
    {
        if (notes.size() < kMostNotes && (word[0] == '#' ? line.rfind(word, 0) == 0 : HasWord(line, word)))
        {
            notes.add(lua.create_table_with("word", word, "meaning", meaning));
        }
    }
    m_host.state->SetValue("data.code.line", file.box.GetCursorLine());
    m_host.state->SetValue("data.code.notes", notes);
}
