/** @file GameView.cpp The picture and the input of the game that plays in the editor. */
#include "editor/GameView.h"

#include <algorithm>
#include <cmath>

using Type = ViewMessage::Type;

bool GameView::Open(const glm::vec2 &window, float pixelRatio, std::string &error)
{
    Close();
    if (!m_link.Open(error))
    {
        return false;
    }
    m_window = glm::max(window, glm::vec2(1.0f));
    m_ratio = pixelRatio;
    m_open = true;
    m_errors = 0;
    m_firstError.clear();
    SendSize(); // Before the game starts, so that its first picture has it.
    return true;
}

void GameView::Close()
{
    m_link.Close();
    m_open = m_focused = m_paused = false;
    m_keys.clear();
    m_buttons.clear();
    m_watched.clear();
    m_values.clear();
    m_changed.clear();
    m_gone = false;
    m_news = true;
    glDeleteFramebuffers(1, &m_framebuffer);
    glDeleteTextures(1, &m_texture);
    m_framebuffer = m_texture = 0;
    m_picture = glm::ivec2(0);
}

void GameView::SendSize()
{
    // As large as on the game's own window on this display, unless that is more than the link takes.
    glm::vec2 pixels = m_window * m_ratio;
    const float most = std::sqrt(static_cast<float>(ViewLink::MaxPixels) / (pixels.x * pixels.y));
    pixels = glm::max(glm::floor(pixels * std::min(most, 1.0f) + (most < 1.0f ? 0.0f : 0.5f)), glm::vec2(1.0f));
    ViewMessage message(Type::Resize);
    message.x = pixels.x;
    message.y = pixels.y;
    message.z = pixels.x / m_window.x;
    m_link.Send(message);
}

void GameView::Update(float pixelRatio, const std::function<bool(const std::string &)> &isKeyDown)
{
    if (!m_open)
    {
        return;
    }
    for (const ViewMessage &message : m_link.Receive())
    {
        if (message.type == Type::Error)
        {
            m_firstError = m_errors++ == 0 ? message.text : m_firstError;
        }
        else if (message.code == m_watch && message.type == Type::Value)
        {
            const std::string text = message.text;
            const size_t middle = text.find('=');
            m_values[text.substr(0, middle)] = {text.substr(middle + 1), static_cast<LiveValue::Kind>(message.action)};
            m_gone = false;
            m_news = true;
        }
        else if (message.code == m_watch && message.type == Type::Gone)
        {
            const std::string key = message.text;
            m_gone = key.empty();
            if (m_gone)
            {
                m_values.clear();
            }
            m_values.erase(key);
            m_news = true;
        }
    }
    if (pixelRatio != m_ratio) // The editor is on another display now.
    {
        m_ratio = pixelRatio;
        SendSize();
    }
    for (auto key = m_keys.begin(); key != m_keys.end();)
    {
        if (isKeyDown(*key))
        {
            ++key;
            continue;
        }
        m_link.Send(ViewMessage(Type::Key, *key)); // Its action is a release.
        key = m_keys.erase(key);
    }

    ViewLink::Picture picture;
    if (m_link.TakePicture(picture))
    {
        const glm::ivec2 size(picture.width, picture.height);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (m_texture == 0)
        {
            glGenTextures(1, &m_texture);
            glGenFramebuffers(1, &m_framebuffer);
        }
        glBindTexture(GL_TEXTURE_2D, m_texture);
        if (size == m_picture)
        {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size.x, size.y, GL_RGBA, GL_UNSIGNED_BYTE, picture.pixels);
        }
        else
        {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.x, size.y, 0, GL_RGBA, GL_UNSIGNED_BYTE, picture.pixels);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            GLint before = 0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &before);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, m_framebuffer);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texture, 0);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(before));
            m_picture = size;
        }
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    m_link.Send(ViewMessage(Type::Next), true);
}

GameView::Rect GameView::Fit(const Rect &area) const
{
    const float scale = std::min(static_cast<float>(area.width) / m_window.x, static_cast<float>(area.height) / m_window.y);
    const glm::ivec2 size = glm::max(glm::ivec2(m_window * scale), glm::ivec2(1));
    return {area.x + (area.width - size.x) / 2, area.y + (area.height - size.y) / 2, size.x, size.y};
}

void GameView::Draw(const Rect &area, int framebufferHeight)
{
    glEnable(GL_SCISSOR_TEST);
    glScissor(area.x, framebufferHeight - area.y - area.height, area.width, area.height);
    glClearColor(0.05f, 0.05f, 0.06f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    if (!HasPicture())
    {
        return;
    }
    const Rect to = Fit(area);
    const int bottom = framebufferHeight - to.y - to.height;
    const bool same = to.width == m_picture.x && to.height == m_picture.y;
    GLint before = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &before);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_framebuffer);
    glBlitFramebuffer(0, 0, m_picture.x, m_picture.y, to.x, bottom, to.x + to.width, bottom + to.height,
                      GL_COLOR_BUFFER_BIT, same ? GL_NEAREST : GL_LINEAR);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(before));
}

void GameView::SetFocused(bool focused)
{
    m_focused = focused && m_open;
    if (!m_focused)
    {
        for (const std::string &key : m_keys)
        {
            m_link.Send(ViewMessage(Type::Key, key));
        }
        m_keys.clear();
    }
}

void GameView::Send(const InputEvent &event, const glm::vec2 &at)
{
    switch (event.type)
    {
    case InputTypes::Key:
    {
        const auto &key = std::get<std::string>(event.input);
        if (key == "UNKNOWN")
        {
            return; // Nobody could tell when it is up again.
        }
        ViewMessage message(Type::Key, key);
        message.action = event.action;
        message.mods = event.mods;
        m_link.Send(message);
        m_keys.insert(key);
        break;
    }
    case InputTypes::Char:
        m_link.Send(ViewMessage(Type::Text, std::get<std::string>(event.input)));
        break;
    case InputTypes::Cursor:
    {
        m_mouse = at * m_window;
        ViewMessage message(Type::Cursor);
        message.x = m_mouse.x;
        message.y = m_mouse.y;
        m_link.Send(message, true);
        break;
    }
    case InputTypes::MouseButton:
    {
        const auto mouse = std::get<glm::vec4>(event.input);
        m_mouse = at * m_window;
        ViewMessage message(Type::MouseButton);
        message.code = static_cast<int>(mouse.z);
        message.action = static_cast<int>(mouse.w);
        message.mods = event.mods;
        message.x = m_mouse.x;
        message.y = m_mouse.y;
        m_link.Send(message);
        if (message.action == InputActions::Press)
        {
            m_buttons.insert(message.code);
        }
        else
        {
            m_buttons.erase(message.code);
        }
        break;
    }
    case InputTypes::Scroll:
    {
        const auto offset = std::get<glm::vec2>(event.input);
        ViewMessage message(Type::Scroll);
        message.x = offset.x;
        message.y = offset.y;
        m_link.Send(message);
        break;
    }
    default:
        break; // The game's window has its own size, and a click comes from the button's press.
    }
}

void GameView::SetPaused(bool paused)
{
    if (m_open && paused != m_paused)
    {
        m_paused = paused;
        m_link.Send(ViewMessage(paused ? Type::Pause : Type::Resume));
    }
}

void GameView::Tick()
{
    SetPaused(true);
    // Without a game this goes nowhere.
    m_link.Send(ViewMessage(Type::Tick));
}

void GameView::Watch(const std::string &object)
{
    if (!m_open || object == m_watched)
    {
        return;
    }
    m_watched = object;
    m_values.clear();
    m_gone = false;
    m_news = true;
    ViewMessage message(Type::Watch, object);
    message.code = ++m_watch;
    m_link.Send(message);
}

void GameView::SetValue(const std::string &key, const std::string &text)
{
    const auto value = m_values.find(key);
    const std::string change = key + "=" + text;
    if (value == m_values.end() || change.size() > ViewMessage::MaxText)
    {
        return;
    }
    m_changed[m_watched].emplace(key, value->second.text); // Keeps the first one.
    value->second.text = text;
    m_news = true;
    m_link.Send(ViewMessage(Type::SetValue, change));
}

const std::map<std::string, std::string> &GameView::GetChanged() const
{
    static const std::map<std::string, std::string> none;
    const auto changed = m_changed.find(m_watched);
    return changed == m_changed.end() ? none : changed->second;
}

void GameView::ResetValue(const std::string &key)
{
    const auto before = GetChanged().find(key);
    if (before != GetChanged().end())
    {
        const std::string text = before->second;
        SetValue(key, text);
        m_changed[m_watched].erase(key);
    }
}
