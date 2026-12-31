/** @file EditorUIElement.cpp The UI view's picture as a tool: click an element to see its code, drag it to change that. */
#include "editor/Editor.h"

#include "controllers/ScriptManager.h"
#include "systems/LuaUIState.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr float kStill = 3.0f; ///< A mouse that moves less is a click.
    constexpr float kTagHeight = 26.0f;

    const glm::vec4 kUnderMouse(1.0f, 0.62f, 0.18f, 0.6f);
    const glm::vec4 kAlong(1.0f, 0.62f, 0.18f, 0.35f); ///< Others that the same rule is for
}

void Editor::AddUIElementMethods(sol::table methods)
{
    methods["showUITab"] = [this](sol::table, const std::string &tab)
    {
        m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
        m_reactiveUI->GetLuaState()->SetValue("data.ui.tab", tab);
        UpdateControls();
    };
    methods["pickElement"] = [this](sol::table, int index)
    {
        if (m_shot && index >= 0 && static_cast<size_t>(index) < m_shot->elements.elements.size())
        {
            SelectElement(index);
        }
    };
    methods["goToElement"] = [this](sol::table, const std::string &where)
    {
        const auto view = LookAtElement();
        if (!view)
        {
            return;
        }
        const auto &files = m_uiPage.GetFiles();
        const auto [inHtml, at] = ElementStyle(view->code, view->page, view->element).GetPlace();
        const size_t tag = view->page.elements[static_cast<size_t>(view->element)].source;
        const bool html = where == "html" || inHtml;
        m_codePanel.ShowTab(html ? files.html : files.css);
        m_codePanel.PointAt(html ? files.html : files.css, PageCode::LineOf(html ? view->code.html : view->code.css, where == "html" ? tag : at));
    };
    methods["setOnlyThis"] = [this](sol::table, bool only)
    {
        m_onlyThisElement = only;
        UpdateControls();
    };
}

bool Editor::IsElementTabOpen() const
{
    return m_reactiveUI->GetLuaState()->GetValue("data.ui.tab").as<std::string>() == "element";
}

void Editor::WatchPage()
{
    const auto code = m_uiPage.GetCode();
    if (!code)
    {
        m_pageRenderer->SetInspector(nullptr);
        return;
    }
    if (m_element && m_elementCode && m_elementCode != code)
    {
        m_element->source = PageCode::Follow(m_elementCode->html, code->html, m_element->source);
    }
    m_elementCode = code;
    m_pageRenderer->SetInspector([code, places = m_uiPage.GetPlaces(), box = m_shots](const std::shared_ptr<litehtml::document> &document)
    {
        auto shot = std::make_shared<PageShot>();
        shot->code = code;
        shot->elements = PageElements::Read(document, std::vector<StyleRule>(code->rules.begin(), code->rules.end()));
        for (auto &element : shot->elements.elements)
        {
            element.source = places(element.source);
        }
        const std::lock_guard<std::mutex> lock(box->mutex);
        box->shot = std::move(shot);
    });
}

float Editor::GetPageScale() const
{
    const float ratio = m_windowManager->GetPixelRatio();
    return m_shot && m_shot->elements.size.x > 0.0f ? static_cast<float>(m_viewportRectW) / ratio / m_shot->elements.size.x : 1.0f;
}

std::optional<glm::vec2> Editor::ToPage(const glm::vec2 &at) const
{
    const auto state = m_reactiveUI->GetLuaState();
    if (!m_uiViewShown || !m_viewportRectValid || !m_shot || IsOverlayOpen() || state->GetValue("data.resizing.active").as<bool>())
    {
        return std::nullopt;
    }
    const float ratio = m_windowManager->GetPixelRatio();
    const glm::vec2 inside = at - glm::vec2(m_viewportRectX, m_viewportRectY) / ratio;
    const glm::vec2 size = glm::vec2(m_viewportRectW, m_viewportRectH) / ratio;
    return inside.x >= 0.0f && inside.y >= 0.0f && inside.x < size.x && inside.y < size.y ? std::make_optional(inside) : std::nullopt;
}

int Editor::GetElement() const
{
    if (!m_element || !m_shot || !m_elementCode)
    {
        return -1;
    }
    const size_t source = m_shot->code == m_elementCode ? m_element->source
                                                        : PageCode::Follow(m_elementCode->html, m_shot->code->html, m_element->source);
    return m_shot->elements.Find(source, m_element->copy);
}

void Editor::SelectElement(int element)
{
    m_heldElement.reset();
    m_handleUnderMouse.reset();
    m_onlyThisElement = false;
    if (element < 0 || !m_shot || !m_elementCode)
    {
        m_element.reset();
        UpdateControls();
        return;
    }
    const PageElement &found = m_shot->elements.elements[static_cast<size_t>(element)];
    m_element = SelectedElement{PageCode::Follow(m_shot->code->html, m_elementCode->html, found.source), found.copy};
    m_reactiveUI->DispatchEvent("click", "focusInput('')", {}); // Keys go to the picture's undo now.
    m_reactiveUI->GetLuaState()->SetValue("data.ui.tab", std::string("element"));

    // Both files go to its code, and the one that shows stays unless it is the state.
    if (const auto view = LookAtElement())
    {
        const auto &files = m_uiPage.GetFiles();
        const auto [inHtml, at] = ElementStyle(view->code, view->page, view->element).GetPlace();
        if (m_codePanel.GetPath() == files.lua)
        {
            m_codePanel.ShowTab(files.css);
        }
        m_codePanel.PointAt(files.html, PageCode::LineOf(view->code.html, view->page.elements[static_cast<size_t>(view->element)].source));
        if (inHtml)
        {
            m_codePanel.ShowTab(files.html); // Its style is there, or nowhere yet.
        }
        else
        {
            m_codePanel.PointAt(files.css, PageCode::LineOf(view->code.css, at));
        }
    }
    UpdateControls();
}

std::optional<Editor::ElementView> Editor::LookAtElement()
{
    const int element = GetElement();
    if (element < 0)
    {
        return std::nullopt;
    }
    const auto &files = m_uiPage.GetFiles();
    ElementView view{PageCode::Read(m_codePanel.GetText(files.html), m_codePanel.GetText(files.css)), m_shot->elements, element};
    // What the picture knows of rules is by their number, so they must be the same ones.
    const auto &drawn = *m_shot->code;
    if (!std::equal(view.code.rules.begin(), view.code.rules.end(), drawn.rules.begin(), drawn.rules.end(),
                    [](const auto &a, const auto &b) { return a.selector == b.selector && a.inHtml == b.inHtml; }))
    {
        return std::nullopt;
    }
    if (view.code.html != drawn.html)
    {
        for (auto &other : view.page.elements)
        {
            other.source = PageCode::Follow(drawn.html, view.code.html, other.source);
        }
    }
    return view.code.FindElement(view.page.elements[static_cast<size_t>(element)].source) ? std::make_optional(std::move(view)) : std::nullopt;
}

bool Editor::SetElement(const ElementStyle::Values &values)
{
    auto state = m_reactiveUI->GetLuaState();
    const auto view = LookAtElement();
    std::string error = view ? "" : "Finish the code first. The picture shows it as it was before.";
    const auto edit = view ? ElementStyle(view->code, view->page, view->element, m_onlyThisElement).Set(values, error) : std::nullopt;
    if (edit)
    {
        const auto &files = m_uiPage.GetFiles();
        const auto write = [&](bool html)
        {
            const std::string &text = html ? edit->code.html : edit->code.css;
            m_codePanel.Edit(html ? files.html : files.css, text, PageCode::LineOf(text, edit->atHtml == html ? edit->at : 0));
        };
        write(!edit->atHtml);
        write(edit->atHtml); // This one shows.
    }
    UpdateControls();
    state->SetValue("data.controls.error", error);
    return edit.has_value();
}

void Editor::UpdateUIElement()
{
    std::shared_ptr<const PageShot> shot;
    {
        const std::lock_guard<std::mutex> lock(m_shots->mutex);
        shot = m_shots->shot;
    }
    if (shot != m_shot && shot && m_uiPage.IsOpen())
    {
        m_shot = shot;
        m_elementUnderMouse = -1;
        const int element = GetElement();
        if (element >= 0 && m_heldElement && m_heldElement->drag)
        {
            m_heldElement->drag->Learn(m_shot->elements.elements[static_cast<size_t>(element)]);
        }
        if (IsElementTabOpen())
        {
            UpdateControls(); // Sizes as they are drawn now
        }
        else
        {
            ShowElement();
        }
    }
    ApplyElementDrag();
    ShowElementTag();
}

bool Editor::HandlePageMouse(const InputEvent &event)
{
    if (event.type == InputTypes::MouseButton)
    {
        const auto mouse = std::get<glm::vec4>(event.input);
        if (static_cast<int>(mouse.z) != MouseButtons::Left)
        {
            return false;
        }
        const auto at = ToPage(glm::vec2(mouse));
        if (static_cast<int>(mouse.w) == InputActions::Release)
        {
            if (!m_heldElement)
            {
                return false;
            }
            // A margin's handle is over other elements, so a click there may mean one of those.
            const bool selects = !m_heldElement->moved && (!m_handleUnderMouse || m_handleUnderMouse->kind == ElementHandle::Kind::Margin);
            EndElementDrag();
            if (selects && at)
            {
                SelectElement(m_shot->elements.FindAt(*at / GetPageScale()));
            }
            return true;
        }
        if (!at)
        {
            return false;
        }
        if (!m_focusedInputField.empty())
        {
            m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
        }
        HeldElement held;
        held.start = *at;
        held.single = (event.mods & InputMods::Shift) != 0;
        held.size = (event.mods & InputMods::Alt) != 0;
        if (const int element = GetElement(); element >= 0)
        {
            held.handle = ElementHandle::FindAt(m_shot->elements.elements[static_cast<size_t>(element)], GetPageScale(), *at);
        }
        m_handleUnderMouse = held.handle && held.handle->kind != ElementHandle::Kind::Body ? held.handle : std::nullopt;
        m_heldElement = held;
        return true;
    }
    if (event.type == InputTypes::Cursor)
    {
        const float ratio = m_windowManager->GetPixelRatio();
        const glm::vec2 inside = std::get<glm::vec2>(event.input) - glm::vec2(m_viewportRectX, m_viewportRectY) / ratio;
        if (m_heldElement)
        {
            if (m_heldElement->handle && (m_heldElement->moved || glm::distance(inside, m_heldElement->start) >= kStill))
            {
                m_heldElement->next = inside; // Also outside of the picture
            }
            return false;
        }
        const auto at = ToPage(std::get<glm::vec2>(event.input));
        m_handleUnderMouse.reset();
        m_elementUnderMouse = -1;
        if (!at)
        {
            return false;
        }
        if (const int element = GetElement(); element >= 0)
        {
            const auto handle = ElementHandle::FindAt(m_shot->elements.elements[static_cast<size_t>(element)], GetPageScale(), *at);
            m_handleUnderMouse = handle && handle->kind != ElementHandle::Kind::Body ? handle : std::nullopt;
        }
        if (!m_handleUnderMouse)
        {
            m_elementUnderMouse = m_shot->elements.FindAt(*at / GetPageScale());
        }
    }
    return false;
}

void Editor::ApplyElementDrag()
{
    if (!m_heldElement || !m_heldElement->next)
    {
        return;
    }
    HeldElement &held = *m_heldElement;
    const glm::vec2 to = *held.next;
    held.next.reset();
    if (!held.drag)
    {
        const auto view = LookAtElement();
        if (!view)
        {
            SetElement({}); // Says why.
            m_heldElement.reset();
            return;
        }
        held.drag.emplace(*held.handle, view->page.elements[static_cast<size_t>(view->element)],
                          ElementStyle(view->code, view->page, view->element, m_onlyThisElement), held.single, held.size);
        m_codePanel.StartStep();
    }
    held.moved = true;
    const auto values = held.drag->To((to - held.start) / GetPageScale());
    if (!values.empty() && !SetElement(values))
    {
        m_heldElement.reset(); // The page's own values set it.
    }
}

void Editor::EndElementDrag()
{
    ApplyElementDrag();
    m_heldElement.reset();
}

void Editor::ShowElement()
{
    auto state = m_reactiveUI->GetLuaState();
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    const int element = GetElement();
    const auto view = LookAtElement();
    state->SetValue("data.ui.element.shown", element >= 0);
    if (element < 0)
    {
        state->SetValue("data.ui.element.note", std::string());
        return;
    }
    if (!view)
    {
        state->SetValue("data.ui.element.note", std::string("The picture shows the page as it was before the code changed."));
        return;
    }
    const auto &elements = view->page.elements;
    const auto &selected = elements[static_cast<size_t>(element)];
    std::vector<sol::table> path;
    for (int at = element; at >= 0; at = elements[static_cast<size_t>(at)].parent)
    {
        if (const auto *tag = view->code.FindElement(elements[static_cast<size_t>(at)].source))
        {
            path.push_back(lua.create_table_with("index", at, "name", ElementStyle::NameOf(*tag), "on", at == element));
        }
    }
    sol::table names = lua.create_table();
    std::for_each(path.rbegin(), path.rend(), [&names](const sol::table &part) { names.add(part); });
    state->SetValue("data.ui.element.path", names);

    const ElementStyle style(view->code, view->page, element);
    const int own = style.GetOwnRule();
    std::string rule, users;
    int line = 0;
    if (own != ElementStyle::Attribute)
    {
        const auto &found = view->code.rules[static_cast<size_t>(own)];
        rule = found.selector;
        line = PageCode::LineOf(found.inHtml ? view->code.html : view->code.css, found.start);
        const int count = view->code.CountUsers(found.selector);
        if (count > 1 && !m_onlyThisElement)
        {
            users = std::to_string(count) + " places in the page use this rule, and all of them change.";
        }
    }
    const int copies = view->page.CountFrom(selected.source);
    std::string note = copies > 1 ? "One line of the HTML makes " + std::to_string(copies) + " of these, so they change together." : "";
    if (rule.empty())
    {
        note += note.empty() ? "" : " ";
        note += "It has no rule of its own, so changes go to its line in the HTML.";
    }
    state->SetValue("data.ui.element.htmlLine", PageCode::LineOf(view->code.html, selected.source));
    state->SetValue("data.ui.element.cssLine", line);
    state->SetValue("data.ui.element.rule", rule);
    state->SetValue("data.ui.element.users", users);
    state->SetValue("data.ui.element.onlyThis", m_onlyThisElement);
    state->SetValue("data.ui.element.note", note);
}

void Editor::ShowElementTag()
{
    const int selected = GetElement();
    const bool drags = m_heldElement && m_heldElement->drag;
    const int element = drags || m_handleUnderMouse ? selected : m_elementUnderMouse;
    std::string text;
    glm::vec2 at(0.0f);
    if (element >= 0 && m_shot && static_cast<size_t>(element) < m_shot->elements.elements.size())
    {
        const PageElement &shown = m_shot->elements.elements[static_cast<size_t>(element)];
        const auto *tag = m_shot->code->FindElement(shown.source);
        const glm::vec2 size = glm::round(shown.box.size);
        text = drags ? m_heldElement->drag->Describe()
                     : (tag ? ElementStyle::NameOf(*tag) : "") + "   " + StyleLength::Write(size.x, "") + " x " + StyleLength::Write(size.y, "");
        const float ratio = m_windowManager->GetPixelRatio();
        const glm::vec2 corner = glm::vec2(m_viewportRectX, m_viewportRectY) / ratio;
        at = corner + glm::max(shown.box.at, glm::vec2(0.0f)) * GetPageScale();
        // Above it, or in its corner where there is no room above. The margin's handle is there too.
        const float above = at.y - kTagHeight - 6.0f;
        at.y = above >= corner.y ? above : at.y + 6.0f;
        at = glm::round(at);
    }
    auto state = m_reactiveUI->GetLuaState();
    const bool changed = state->GetValue("data.ui.tag.text").as<std::string>() != text || state->GetValue("data.ui.tag.x").as<int>() != static_cast<int>(at.x) ||
                         state->GetValue("data.ui.tag.y").as<int>() != static_cast<int>(at.y);
    if (changed)
    {
        state->SetValue("data.ui.tag.shown", !text.empty());
        state->SetValue("data.ui.tag.text", text);
        state->SetValue("data.ui.tag.x", static_cast<int>(at.x));
        state->SetValue("data.ui.tag.y", static_cast<int>(at.y));
    }
}

std::vector<ScreenLine> Editor::GetElementLines() const
{
    std::vector<ScreenLine> lines;
    if (!m_shot)
    {
        return lines;
    }
    const float scale = GetPageScale();
    const auto &elements = m_shot->elements.elements;
    const auto add = [&lines](const std::vector<ScreenLine> &more) { lines.insert(lines.end(), more.begin(), more.end()); };
    const int selected = GetElement();
    if (selected >= 0)
    {
        const PageElement &element = elements[static_cast<size_t>(selected)];
        const int rule = ElementStyle(*m_shot->code, m_shot->elements, selected, m_onlyThisElement).GetOwnRule();
        for (size_t i = 0; i < elements.size(); ++i)
        {
            const auto &rules = elements[i].rules;
            const bool along = std::any_of(rules.begin(), rules.end(), [rule](const auto &one) { return static_cast<int>(one.first) == rule; });
            if (static_cast<int>(i) != selected && (along || elements[i].source == element.source))
            {
                add(ElementHandle::Outline(elements[i].box, scale, kAlong, 2.0f));
            }
        }
        add(ElementHandle::Draw(element, scale, m_heldElement && m_heldElement->drag ? m_heldElement->handle : m_handleUnderMouse));
    }
    if (m_elementUnderMouse >= 0 && m_elementUnderMouse != selected && static_cast<size_t>(m_elementUnderMouse) < elements.size() && !m_heldElement)
    {
        add(ElementHandle::Outline(elements[static_cast<size_t>(m_elementUnderMouse)].box, scale, kUnderMouse, 1.5f));
    }
    return lines;
}
