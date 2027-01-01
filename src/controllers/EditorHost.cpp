/** @file EditorHost.cpp Pictures to the editor, input and pauses from it. */
#include "controllers/EditorHost.h"
#include "controllers/WindowManager.h"
#include "util/InputEvent.h"

#include "quill/sinks/Sink.h"

#include <set>

namespace
{
    /// Passes on the first line of each error, once. Quill calls it from its own thread.
    class ErrorSink : public quill::Sink
    {
    public:
        explicit ErrorSink(ViewLink &link) : m_link(link) {}

    protected:
        void write_log(quill::MacroMetadata const *, uint64_t, std::string_view, std::string_view, std::string const &,
                       std::string_view, quill::LogLevel level, std::string_view, std::string_view,
                       std::vector<std::pair<std::string, std::string>> const *, std::string_view message,
                       std::string_view) override
        {
            constexpr size_t most = 100; // A script can put a new number into its message every time.
            if (level < quill::LogLevel::Error || m_seen.size() >= most)
            {
                return;
            }
            const std::string line(message.substr(0, message.find('\n')));
            if (m_seen.insert(line).second)
            {
                m_link.Send(ViewMessage(ViewMessage::Type::Error, line));
            }
        }
        void flush_sink() override {}

    private:
        ViewLink &m_link;
        std::set<std::string> m_seen;
    };

    bool IsRelease(const ViewMessage &message)
    {
        return (message.type == ViewMessage::Type::Key || message.type == ViewMessage::Type::MouseButton) &&
               message.action == InputActions::Release;
    }

    /// The same for the press and the release of one key or button. Empty for other input.
    std::string NameOf(const ViewMessage &message)
    {
        switch (message.type)
        {
        case ViewMessage::Type::Key:
            return message.text;
        case ViewMessage::Type::MouseButton:
            return "mouse " + std::to_string(message.code);
        default:
            return "";
        }
    }
}

std::shared_ptr<quill::Sink> EditorHost::MakeErrorSink()
{
    return std::make_shared<ErrorSink>(m_link);
}

bool EditorHost::Start()
{
    // The editor says the size before it starts the game.
    Receive();
    glGenFramebuffers(1, &m_framebuffer);
    glGenRenderbuffers(1, &m_color);
    glGenRenderbuffers(1, &m_depth);
    ResizePicture();
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        LOG_CRITICAL("[EditorHost] No picture of {}x{} for the editor", m_size.x, m_size.y);
        return false;
    }
    return true;
}

void EditorHost::Stop()
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &m_framebuffer);
    glDeleteRenderbuffers(1, &m_color);
    glDeleteRenderbuffers(1, &m_depth);
    m_framebuffer = m_color = m_depth = 0;
}

void EditorHost::ResizePicture()
{
    glBindRenderbuffer(GL_RENDERBUFFER, m_color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, m_size.x, m_size.y);
    glBindRenderbuffer(GL_RENDERBUFFER, m_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, m_size.x, m_size.y);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_color);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depth);
}

void EditorHost::Receive()
{
    for (const ViewMessage &message : m_link.Receive())
    {
        switch (message.type)
        {
        case ViewMessage::Type::Next:
            m_roomForNext = true;
            break;
        case ViewMessage::Type::Resize:
            m_size = glm::max(glm::ivec2(message.x, message.y), glm::ivec2(1));
            m_ratio = message.z > 0.0f ? message.z : 1.0f;
            m_resized = m_redraw = true;
            break;
        case ViewMessage::Type::Pause:
            m_paused = true;
            break;
        case ViewMessage::Type::Resume:
            m_paused = false;
            m_ticks = 0;
            break;
        case ViewMessage::Type::Tick:
            m_ticks += m_paused ? 1 : 0;
            break;
        case ViewMessage::Type::Close:
            m_closed = true;
            break;
        case ViewMessage::Type::Watch:
            m_watched = message.text;
            m_watch = message.code;
            m_changes.clear();
            m_reported.clear();
            m_reportedGone = false;
            m_reportNow = true;
            break;
        case ViewMessage::Type::SetValue:
            m_changes.emplace_back(message.text);
            break;
        default:
            // The mouse can move a lot while the game is paused, and only its last place counts then.
            if (message.type == ViewMessage::Type::Cursor && !m_input.empty() &&
                m_input.back().type == ViewMessage::Type::Cursor)
            {
                m_input.pop_back();
            }
            m_input.push_back(message);
        }
    }
    m_closed = m_closed || !m_link.IsOpen();
}

void EditorHost::Poll(WindowManager &window)
{
    Receive();
    if (m_closed)
    {
        window.CloseWindow();
        return;
    }
    if (m_resized)
    {
        m_resized = false;
        ResizePicture();
        window.SendResize(m_size);
    }
    for (const std::string &change : m_changes)
    {
        const size_t middle = change.find('=');
        const std::string key = change.substr(0, middle);
        LiveValues::Set(m_watched, key, middle == std::string::npos ? "" : change.substr(middle + 1));
        m_reported.erase(key); // The editor hears what it is now, also if that is what it was.
        m_reportNow = m_redraw = true;
    }
    m_changes.clear();
    if (m_reportNow)
    {
        Report();
    }
    if (m_paused && !m_ticking)
    {
        return; // The next tick gets the input.
    }
    // A quick tap arrives as a press and a release together. Scripts that ask whether a key is down must see it
    // for a frame, so the release waits.
    std::set<std::string> pressed;
    std::set<std::string> waiting; // Keys and buttons of which something waits, so the rest of theirs does too
    std::deque<ViewMessage> later;
    for (const ViewMessage &message : m_input)
    {
        const std::string name = NameOf(message);
        if (waiting.count(name) || (IsRelease(message) && pressed.count(name)))
        {
            waiting.insert(name);
            later.push_back(message);
            continue;
        }
        if (message.action == InputActions::Press)
        {
            pressed.insert(name);
        }
        Play(window, message);
    }
    m_input = std::move(later);
}

void EditorHost::Play(WindowManager &window, const ViewMessage &message)
{
    const glm::vec2 at(message.x, message.y);
    switch (message.type)
    {
    case ViewMessage::Type::Key:
        window.SetTestKeyPressed(message.text, message.action != InputActions::Release);
        if (message.action != InputActions::Release)
        {
            window.SendTestKey(message.text, message.mods, message.action);
        }
        break;
    case ViewMessage::Type::Text:
        window.SendTestText(message.text);
        break;
    case ViewMessage::Type::Cursor:
        window.SendTestCursor(at);
        break;
    case ViewMessage::Type::MouseButton:
        window.SendTestMouseButton(at, message.action == InputActions::Press, message.code, message.mods);
        break;
    case ViewMessage::Type::Scroll:
        window.SendTestScroll(at);
        break;
    default:
        break;
    }
}

void EditorHost::Report()
{
    constexpr int pictures = 6; // About ten times a second. Faster, nobody can read it.
    m_untilReport = pictures;
    m_reportNow = false;
    if (m_watched.empty())
    {
        return;
    }
    const auto send = [this](ViewMessage message)
    {
        message.code = m_watch;
        m_link.Send(message);
    };
    const auto values = LiveValues::Read(m_watched);
    if (!values)
    {
        if (!m_reportedGone)
        {
            send(ViewMessage(ViewMessage::Type::Gone));
        }
        m_reported.clear();
        m_reportedGone = true;
        return;
    }
    m_reportedGone = false;
    for (const auto &[key, value] : *values)
    {
        const auto known = m_reported.find(key);
        const std::string text = key + "=" + value.text;
        if ((known != m_reported.end() && known->second == value) || text.size() > ViewMessage::MaxText)
        {
            continue; // A part of a text would be wrong, so a long one isn't there.
        }
        ViewMessage message(ViewMessage::Type::Value, text);
        message.action = static_cast<int>(value.kind);
        send(message);
    }
    for (const auto &[key, value] : m_reported)
    {
        if (values->count(key) == 0)
        {
            send(ViewMessage(ViewMessage::Type::Gone, key));
        }
    }
    m_reported = *values;
}

void EditorHost::Present()
{
    if (m_ticking || --m_untilReport <= 0)
    {
        Report();
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    if (std::uint8_t *pixels = m_link.BeginPicture(m_size.x, m_size.y))
    {
        // Waits for the graphics card, which is fine: until the editor's next frame there is nothing else to do.
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, m_size.x, m_size.y, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        m_link.EndPicture();
    }
    // At most one frame ahead of the editor. If the game is the slower one, there is room already.
    while (!m_roomForNext && !m_closed)
    {
        m_link.Wait(1000);
        Receive();
    }
    m_roomForNext = false;
}

FrameCommand EditorHost::NextFrame()
{
    m_ticking = false;
    if (!m_paused)
    {
        m_redraw = false;
        return FrameCommand::Run;
    }
    if (m_ticks > 0)
    {
        --m_ticks;
        m_ticking = true;
        m_redraw = false;
        return FrameCommand::Tick;
    }
    if (m_redraw)
    {
        m_redraw = false;
        return FrameCommand::Redraw;
    }
    m_link.Wait(1000);
    return FrameCommand::Wait;
}
