/** @file EditorUIView.cpp The editor's UI view: a game's pages, drawn as the game does, next to their code and values. */
#include "editor/Editor.h"

#include "controllers/ScriptManager.h"
#include "systems/LuaUIState.h"
#include "util/ConfigLoader.h"
#include "util/Logger.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    fs::path Whole(const std::string &path)
    {
        std::error_code error;
        const fs::path whole = fs::weakly_canonical(path, error);
        return error ? fs::path(path) : whole;
    }

    /// Whether a game sets the size of its page itself, going by its scripts and the page's state file. Most don't.
    bool SetsPageSize(const std::string &config, const std::string &stateFile)
    {
        std::vector<fs::path> files{stateFile};
        std::error_code error;
        for (auto entry = fs::recursive_directory_iterator(fs::path(config).parent_path().parent_path() / "scripts", error);
             !error && entry != fs::recursive_directory_iterator(); entry.increment(error))
        {
            if (entry->path().extension() == ".lua")
            {
                files.push_back(entry->path());
            }
        }
        return std::any_of(files.begin(), files.end(),
                           [](const fs::path &file)
                           {
                               std::ifstream stream(file);
                               const std::string text{std::istreambuf_iterator<char>(stream), {}};
                               return text.find(":SetPixelRatio(") != std::string::npos;
                           });
    }
}

bool Editor::IsUIViewOpen() const
{
    const auto view = m_reactiveUI->GetLuaState()->GetValue("data.activeView");
    return view.is<std::string>() && view.as<std::string>() == "ui";
}

void Editor::AddUIPageMethods(sol::table methods)
{
    const auto endTyping = [this]() { m_reactiveUI->DispatchEvent("click", "focusInput('')", {}); };
    methods["openPage"] = [this, endTyping](sol::table, const std::string &name)
    {
        endTyping();
        OpenUIPage(name);
    };
    methods["createPage"] = [this, endTyping](sol::table)
    {
        endTyping();
        auto state = m_reactiveUI->GetLuaState();
        const auto name = state->GetValue("data.ui.newName").as<std::string>();
        std::string error;
        if (m_templateManager->TemplateExists(name))
        {
            error = "There is a page named " + name + " already.";
        }
        else if (!m_templateManager->CreateTemplate(name))
        {
            error = "A page needs a name of letters, numbers, - and _.";
        }
        else
        {
            state->SetValue("data.ui.newName", std::string());
            OpenUIPages(name);
        }
        state->SetValue("data.ui.error", error);
    };
    methods["showScreen"] = [this, endTyping](sol::table, int index)
    {
        endTyping();
        const auto screens = m_uiPage.GetScreens();
        if (index < 0 || static_cast<size_t>(index) >= screens.size())
        {
            return;
        }
        const bool shows = m_uiPage.ShowScreen(static_cast<size_t>(index));
        ShowUIPage();
        m_codePanel.ShowTab(m_uiPage.GetFiles().html);
        m_codePanel.GoTo(screens[static_cast<size_t>(index)].line);
        m_reactiveUI->GetLuaState()->SetValue("data.ui.error", shows ? std::string() : "Set the values on the right to see it: what its v-if needs can't be found here.");
    };
    methods["setBehind"] = [this](sol::table, const std::string &what)
    {
        m_reactiveUI->GetLuaState()->SetValue("data.ui.behind", what);
    };
    methods["setPageSize"] = [this](sol::table, bool normal)
    {
        m_reactiveUI->GetLuaState()->SetValue("data.ui.normalSize", normal);
        ShowUIPage();
    };
    methods["openGameScene"] = [this](sol::table)
    {
        m_reactiveUI->GetLuaState()->SetValue("data.scene.path", conf.GetResources().Find(m_pageGame.ScenePath));
        OpenSceneDocument();
        ShowUIPage();
    };
}

void Editor::UpdateUIView()
{
    const bool open = IsUIViewOpen();
    if (open == m_uiViewShown)
    {
        if (open)
        {
            UpdateUIElement();
        }
        return;
    }
    m_uiViewShown = open;
    m_reactiveUI->DispatchEvent("click", "focusInput('')", {}); // What was typed in belongs to the other view.
    if (open)
    {
        // Look from where the game does. The way back is kept.
        m_cameraBefore = *m_camera;
        m_viewBefore.emplace(*m_view);
        m_view->Reset();
        const auto shown = std::find_if(m_uiPages.begin(), m_uiPages.end(),
                                        [this](const auto &page) { return m_uiPage.HasFile(page.second.html); });
        OpenUIPages(shown != m_uiPages.end() ? shown->first : "");
        return;
    }
    if (m_viewBefore)
    {
        *m_camera = *m_cameraBefore;
        m_view.emplace(*m_viewBefore);
    }
    m_viewBefore.reset();
    m_cameraBefore.reset();
    ShowViewMoved();
    UpdateControls();
}

void Editor::OpenUIPages(const std::string &name)
{
    auto state = m_reactiveUI->GetLuaState();
    sol::table pages = ScriptManager::GetInstance().GetLuaState().create_table();
    m_uiPages.clear();
    const ResourceFolders resources = conf.GetResources();
    const std::string config = resources.Find(state->GetValue("data.play.configPath").as<std::string>());
    m_pageGame = Config();
    const bool loaded = ConfigLoader::LoadConfig(config, m_pageGame);
    const UIPage::Files game{resources.Find(m_pageGame.HTMLPath), resources.Find(m_pageGame.CSSPath), resources.Find(m_pageGame.LuaStatePath)};
    if (!loaded || m_pageGame.HTMLPath.empty())
    {
        m_uiPage.Close();
        state->SetValue("data.ui.folder", std::string());
        state->SetValue("data.ui.pages", pages);
        state->SetValue("data.ui.error", config + (loaded ? " names no page (htmlPath)." : " can't be read."));
        ShowUIPage();
        return;
    }

    const auto folderOf = [](const std::string &file) { return fs::path(file).parent_path().generic_string(); };
    m_templateManager = &UITemplateManager::GetInstance();
    m_templateManager->Initialize(folderOf(game.html), folderOf(game.css), folderOf(game.lua));
    for (const auto &page : m_templateManager->ListTemplates())
    {
        // A page without a style or state of its own is shown with the game's.
        const bool isGames = Whole(page.htmlPath) == Whole(game.html);
        m_uiPages[page.name] = {page.htmlPath, !isGames && page.hasCSS ? page.cssPath : game.css,
                                !isGames && page.hasLua ? page.luaPath : game.lua};
        pages.add(ScriptManager::GetInstance().GetLuaState().create_table_with("name", page.name, "path", page.htmlPath));
    }
    state->SetValue("data.ui.pages", pages);
    state->SetValue("data.ui.folder", folderOf(game.html));
    state->SetValue("data.ui.normalSize", SetsPageSize(config, game.lua));
    OpenUIPage(m_uiPages.count(name) != 0 ? name : fs::path(game.html).stem().string());
}

void Editor::OpenUIPage(const std::string &name)
{
    const auto page = m_uiPages.find(name);
    m_reactiveUI->GetLuaState()->SetValue("data.ui.error", page != m_uiPages.end() ? std::string() : "There is no page named " + name + ".");
    if (page == m_uiPages.end() || page->second.html != m_uiPage.GetFiles().html)
    {
        SelectElement(-1);
    }
    if (page == m_uiPages.end())
    {
        m_uiPage.Close();
    }
    else if (page->second.html != m_uiPage.GetFiles().html)
    {
        m_uiPage.Open(page->second);
    }
    else
    {
        m_uiPage.Reload();
    }
    ShowUIPage();
}

void Editor::ShowUIPage()
{
    auto state = m_reactiveUI->GetLuaState();
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    if (!m_uiViewShown)
    {
        return; // A file of the page was saved elsewhere. Opening the view shows it.
    }
    const glm::ivec2 size = GetUIPageSize();
    if (!m_pageRenderer)
    {
        m_pageRenderer = std::make_unique<HTMLRendererMT>();
        m_pageRenderer->Initialize(size.x, size.y);
    }
    m_pageRenderer->Resize(size.x, size.y);
    const float ratio = m_windowManager->GetPixelRatio();
    state->SetValue("data.ui.sharpDisplay", ratio > 1.0f);
    m_pageRenderer->SetPixelRatio(state->GetValue("data.ui.normalSize").as<bool>() ? ratio : 1.0f);
    if (m_uiPage.IsOpen())
    {
        WatchPage();
        // A page that never was whole shows nothing, not the page before it.
        m_pageRenderer->LoadHTML(m_uiPage.GetHTML().empty() ? "<html></html>" : m_uiPage.GetHTML());
    }

    sol::table screens = lua.create_table();
    for (const auto &screen : m_uiPage.GetScreens())
    {
        screens.add(lua.create_table_with("index", static_cast<int>(screens.size()), "name", screen.name, "shown", screen.shown));
    }
    state->SetValue("data.ui.screens", screens);
    state->SetValue("data.ui.page", m_uiPage.GetFiles().html);
    state->SetValue("data.ui.sceneOpen", IsGameSceneOpen());
    UpdateControls(); // Lists the values, and offers the code.
}

glm::ivec2 Editor::GetUIPageSize() const
{
    // In framebuffer pixels. How many of them a CSS pixel takes is up to the game: see ShowUIPage().
    const float ratio = m_windowManager->GetPixelRatio();
    return glm::max(glm::ivec2(glm::round(glm::vec2(m_pageGame.WindowWidth, m_pageGame.WindowHeight) * ratio)), glm::ivec2(1));
}

void Editor::FitUIPage(int &x, int &y, int &width, int &height) const
{
    const glm::vec2 page(GetUIPageSize());
    const float scale = std::min(static_cast<float>(width) / page.x, static_cast<float>(height) / page.y);
    const glm::ivec2 fit = glm::max(glm::ivec2(page * scale), glm::ivec2(1));
    x += (width - fit.x) / 2;
    y += (height - fit.y) / 2;
    width = fit.x;
    height = fit.y;
}

void Editor::DrawUIPage(int fbX, int fbY, int fbWidth, int fbHeight, bool overScene)
{
    if (!overScene)
    {
        glEnable(GL_SCISSOR_TEST);
        glScissor(fbX, fbY, fbWidth, fbHeight);
        glClearColor(0.08f, 0.08f, 0.09f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
    }
    if (m_pageRenderer && m_uiPage.IsOpen())
    {
        const glm::ivec2 size = GetUIPageSize();
        m_pageRenderer->Resize(size.x, size.y); // The window may have moved to another display.
        glViewport(fbX, fbY, fbWidth, fbHeight);
        m_pageRenderer->Render();
        if (!m_pageLines)
        {
            m_pageLines = std::make_unique<ScreenLines>();
            m_pageLines->Initialize();
        }
        const float ratio = m_windowManager->GetPixelRatio();
        m_pageLines->Draw(GetElementLines(), glm::vec2(fbWidth, fbHeight) / ratio, ratio);
    }
}

bool Editor::IsGameSceneOpen() const
{
    return !m_pageGame.ScenePath.empty() && !m_sceneSession.GetPath().empty() &&
           Whole(conf.GetResources().Find(m_pageGame.ScenePath)) == Whole(m_sceneSession.GetPath());
}

bool Editor::IsGameSceneShown() const
{
    const auto state = m_reactiveUI->GetLuaState();
    return state->GetValue("data.ui.sceneOpen").as<bool>() && state->GetValue("data.ui.behind").as<std::string>() == "scene";
}
