/** @file EditorColorPick.cpp The color picker in the right panel, for any setting that is a color. */
#include "editor/Editor.h"

#include "controllers/ScriptManager.h"
#include "editor/ColorText.h"
#include "systems/LuaUIState.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
    constexpr size_t kMostColors = 16; ///< Of the page's or the table's own, to choose from

    std::string Percent(float share)
    {
        char text[16];
        std::snprintf(text, sizeof(text), "%.1f", std::clamp(share, 0.0f, 1.0f) * 100.0f);
        return text;
    }
}

void Editor::AddColorMethods(sol::table methods)
{
    methods["pickColor"] = [this](sol::table, const std::string &key)
    {
        m_reactiveUI->DispatchEvent("click", "focusInput('')", {});
        const bool closes = m_colorPick && m_colorPick->key == key;
        m_colorPick.reset();
        if (!closes)
        {
            m_colorPick.emplace();
            m_colorPick->key = key;
        }
        UpdateControls();
    };
    methods["pressColor"] = [this](sol::table, const std::string &part, sol::table event)
    {
        if (m_colorPick)
        {
            m_codePanel.StartStep();
            m_colorPick->held = part;
            m_colorPick->next = glm::vec2(event.get_or("across", 0.0f), event.get_or("down", 0.0f));
        }
    };
    methods["dragColor"] = [this](sol::table, sol::table event)
    {
        if (m_colorPick && !m_colorPick->held.empty())
        {
            m_colorPick->next = glm::vec2(event.get_or("across", 0.0f), event.get_or("down", 0.0f));
        }
    };
    methods["releaseColor"] = [this](sol::table)
    {
        ApplyColorPick();
        if (m_colorPick)
        {
            m_colorPick->held.clear();
        }
    };
    methods["useColor"] = [this](sol::table, const std::string &color)
    {
        if (m_colorPick)
        {
            m_codePanel.StartStep();
            SetControl(m_colorPick->key, color);
        }
    };
}

void Editor::ApplyColorPick()
{
    if (!m_colorPick || !m_colorPick->next)
    {
        return;
    }
    const glm::vec2 at = glm::clamp(*m_colorPick->next, 0.0f, 1.0f);
    m_colorPick->next.reset();
    glm::vec4 &hue = m_colorPick->hue;
    if (m_colorPick->held == "field")
    {
        hue.y = at.x;
        hue.z = 1.0f - at.y;
        hue.w = hue.w > 0.0f ? hue.w : 1.0f; // Whoever picks a color for something clear wants to see it.
    }
    else if (m_colorPick->held == "hue")
    {
        hue.x = std::min(at.x, 0.999f); // The end is the same red as the start.
    }
    else
    {
        hue.w = at.x;
    }
    const std::string color = ColorText::Write(ColorText::FromHue(hue), m_colorPick->written);
    if (color != m_colorPick->written)
    {
        m_colorPick->written = color;
        SetControl(m_colorPick->key, color);
    }
    else
    {
        UpdateControls(); // The hue of a gray moved.
    }
}

sol::object Editor::ShowColorPick(const EditorSetting &setting)
{
    sol::state &lua = ScriptManager::GetInstance().GetLuaState();
    if (!m_colorPick || m_colorPick->key != setting.control.key)
    {
        return sol::make_object(lua, sol::lua_nil);
    }
    if (setting.value != m_colorPick->written)
    {
        // Typed, undone or of another element
        if (const auto color = ColorText::Read(setting.value))
        {
            const float before = m_colorPick->hue.x;
            m_colorPick->hue = ColorText::ToHue(*color);
            m_colorPick->hue.x = m_colorPick->hue.y > 0.0f ? m_colorPick->hue.x : before;
        }
        m_colorPick->written = setting.value;
    }
    const glm::vec4 &hue = m_colorPick->hue;
    glm::vec4 whole = ColorText::FromHue(hue);
    whole.w = 1.0f;
    glm::vec4 clear = whole;
    clear.w = 0.0f;
    sol::table colors = lua.create_table();
    if (IsUIViewOpen())
    {
        for (const auto &color : ColorText::List(m_codePanel.GetText(m_uiPage.GetFiles().css), kMostColors))
        {
            colors.add(color);
        }
    }
    if (const DataTable *table = IsTablesViewOpen() ? GetOpenTable() : nullptr)
    {
        for (const auto &color : ColorText::List(m_codePanel.GetText(table->path), kMostColors))
        {
            colors.add(color);
        }
    }
    return lua.create_table_with("across", Percent(hue.y), "down", Percent(1.0f - hue.z), "hue", Percent(hue.x), "solid", Percent(hue.w),
                                 "pure", ColorText::Write(ColorText::FromHue({hue.x, 1.0f, 1.0f, 1.0f})), "whole", ColorText::Write(whole),
                                 "clear", ColorText::Write(clear), "colors", colors);
}
