/** @file ViewLink.cpp Shared memory and a pair of sockets between the editor and the game in its view. */
#include "util/ViewLink.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <new>
#include <type_traits>

#if defined(__APPLE__) || defined(__linux__)
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static_assert(std::is_trivially_copyable_v<ViewMessage>);

ViewMessage::ViewMessage(Type kind, const std::string &words) : type(kind)
{
    size_t length = std::min(words.size(), sizeof(text) - 1);
    // Don't cut a letter of several bytes in half.
    while (length > 0 && length < words.size() && (static_cast<unsigned char>(words[length]) & 0xC0) == 0x80)
    {
        --length;
    }
    std::memcpy(text, words.data(), length);
}

/// The start of the shared memory. The pictures follow at PicturesAt.
struct ViewLink::Shared
{
    static constexpr std::uint32_t Mark = 0x494D5631; ///< Tells that the memory is one of ours
    static constexpr std::uint32_t New = 4;           ///< Added to the place of a picture that nobody has taken yet
    static constexpr size_t PictureBytes = static_cast<size_t>(MaxPixels) * 4;
    static constexpr size_t PicturesAt = 65536; ///< A whole number of memory pages everywhere
    static constexpr size_t Bytes = PicturesAt + 3 * PictureBytes;

    std::uint32_t mark = Mark;
    std::atomic<std::uint32_t> newest{1}; ///< Place 0, 1 or 2 of the picture between the two sides
    struct
    {
        std::int32_t width = 0;
        std::int32_t height = 0;
    } sizes[3];

    std::uint8_t *At(unsigned place) { return reinterpret_cast<std::uint8_t *>(this) + PicturesAt + place * PictureBytes; }
};

#if defined(__APPLE__) || defined(__linux__)

namespace
{
    std::string Reason(const char *what)
    {
        return std::string(what) + ": " + std::strerror(errno);
    }

    /// Moves a handle out of the low numbers, which the game's process gets its own ends at, and keeps it from other processes.
    int Tuck(int handle)
    {
        const int moved = fcntl(handle, F_DUPFD_CLOEXEC, 10);
        close(handle);
        return moved;
    }

    void SetUp(int socket)
    {
        fcntl(socket, F_SETFL, fcntl(socket, F_GETFL) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
        const int on = 1;
        setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on)); // Linux has a flag for each send() instead.
#endif
    }
}

bool ViewLink::Open(std::string &error)
{
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free, "Two processes can only share an atomic without a lock.");
    Close();
    static std::atomic<unsigned> count{0};
    const std::string name = "/imhotep-" + std::to_string(getpid()) + "-" + std::to_string(++count);
    const int memory = shm_open(name.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
    if (memory < 0)
    {
        error = Reason("No shared memory for the picture");
        return false;
    }
    shm_unlink(name.c_str()); // The handles keep it, so nothing stays behind after a crash.
    m_memory = Tuck(memory);
    int ends[2] = {-1, -1};
    if (m_memory < 0 || ftruncate(m_memory, static_cast<off_t>(Shared::Bytes)) != 0 || !Map(error))
    {
        error = error.empty() ? Reason("No shared memory for the picture") : error;
        Close();
        return false;
    }
    new (m_shared) Shared();
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends) != 0)
    {
        error = Reason("No connection to the game");
        Close();
        return false;
    }
    m_socket = Tuck(ends[0]);
    m_otherEnd = Tuck(ends[1]);
    if (m_socket < 0 || m_otherEnd < 0)
    {
        error = Reason("No connection to the game");
        Close();
        return false;
    }
    SetUp(m_socket);
    m_place = 2;
    m_open = true;
    return true;
}

bool ViewLink::Join(int memory, int socket, std::string &error)
{
    Close();
    struct stat size = {};
    if (fstat(memory, &size) != 0 || size.st_size < static_cast<off_t>(Shared::Bytes))
    {
        error = "The editor's shared memory isn't there.";
        return false;
    }
    m_memory = memory;
    m_socket = socket;
    if (!Map(error))
    {
        Close();
        return false;
    }
    if (m_shared->mark != Shared::Mark)
    {
        error = "The editor's shared memory isn't as expected.";
        Close();
        return false;
    }
    fcntl(memory, F_SETFD, FD_CLOEXEC);
    fcntl(socket, F_SETFD, FD_CLOEXEC);
    SetUp(m_socket);
    m_place = 0;
    m_open = true;
    return true;
}

bool ViewLink::Map(std::string &error)
{
    void *memory = mmap(nullptr, Shared::Bytes, PROT_READ | PROT_WRITE, MAP_SHARED, m_memory, 0);
    if (memory == MAP_FAILED)
    {
        error = Reason("No room for the picture");
        return false;
    }
    m_shared = static_cast<Shared *>(memory);
    return true;
}

void ViewLink::CloseOtherEnd()
{
    if (m_otherEnd >= 0)
    {
        close(m_otherEnd);
        m_otherEnd = -1;
    }
}

void ViewLink::Close()
{
    m_open = false;
    CloseOtherEnd();
    if (m_shared)
    {
        munmap(m_shared, Shared::Bytes);
        m_shared = nullptr;
    }
    for (int *handle : {&m_memory, &m_socket})
    {
        if (*handle >= 0)
        {
            close(*handle);
            *handle = -1;
        }
    }
    m_waiting.clear();
    m_arrived.clear();
}

void ViewLink::Send(const ViewMessage &message, bool droppable)
{
    const std::lock_guard<std::mutex> lock(m_sendMutex);
    if (!m_open)
    {
        return;
    }
    Flush();
    if (droppable && !m_waiting.empty())
    {
        return;
    }
    m_waiting.append(reinterpret_cast<const char *>(&message), sizeof(message));
    Flush();
}

void ViewLink::Flush()
{
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    while (!m_waiting.empty())
    {
        const ssize_t sent = send(m_socket, m_waiting.data(), m_waiting.size(), flags);
        if (sent < 0 && errno == EINTR)
        {
            continue;
        }
        if (sent <= 0)
        {
            // Full: the rest goes with the next message. Gone: Receive() finds out, after reading what is left.
            return;
        }
        m_waiting.erase(0, static_cast<size_t>(sent));
    }
}

std::vector<ViewMessage> ViewLink::Receive()
{
    if (m_open)
    {
        // What didn't fit before. macOS has room for few messages, and maybe nothing else is sent for a while.
        const std::lock_guard<std::mutex> lock(m_sendMutex);
        Flush();
    }
    std::vector<ViewMessage> messages;
    char buffer[sizeof(ViewMessage) * 32];
    while (m_open)
    {
        const ssize_t read = recv(m_socket, buffer, sizeof(buffer), 0);
        if (read > 0)
        {
            m_arrived.append(buffer, static_cast<size_t>(read));
            continue;
        }
        if (read < 0 && errno == EINTR)
        {
            continue;
        }
        if (read == 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
        {
            m_open = false;
        }
        break;
    }
    size_t at = 0;
    for (; at + sizeof(ViewMessage) <= m_arrived.size(); at += sizeof(ViewMessage))
    {
        ViewMessage message;
        std::memcpy(&message, m_arrived.data() + at, sizeof(message));
        message.text[sizeof(message.text) - 1] = '\0';
        messages.push_back(message);
    }
    m_arrived.erase(0, at);
    return messages;
}

bool ViewLink::Wait(int milliseconds)
{
    if (!m_open)
    {
        return true;
    }
    pollfd waiting = {m_socket, POLLIN, 0};
    return poll(&waiting, 1, milliseconds) > 0;
}

#else

namespace
{
    constexpr const char *kNotHere = "A game can play inside the editor on macOS and Linux only.";
}

bool ViewLink::Open(std::string &error)
{
    error = kNotHere;
    return false;
}

bool ViewLink::Join(int, int, std::string &error)
{
    error = kNotHere;
    return false;
}

bool ViewLink::Map(std::string &) { return false; }
void ViewLink::CloseOtherEnd() {}
void ViewLink::Close() {}
void ViewLink::Send(const ViewMessage &, bool) {}
void ViewLink::Flush() {}
std::vector<ViewMessage> ViewLink::Receive() { return {}; }
bool ViewLink::Wait(int) { return true; }

#endif

std::uint8_t *ViewLink::BeginPicture(int width, int height)
{
    if (!m_shared || width <= 0 || height <= 0 || width > MaxPixels / height)
    {
        return nullptr;
    }
    m_shared->sizes[m_place].width = width;
    m_shared->sizes[m_place].height = height;
    return m_shared->At(m_place);
}

void ViewLink::EndPicture()
{
    m_place = m_shared->newest.exchange(m_place | Shared::New, std::memory_order_acq_rel) & 3u;
}

bool ViewLink::TakePicture(Picture &picture)
{
    if (!m_shared || (m_shared->newest.load(std::memory_order_acquire) & Shared::New) == 0)
    {
        return false;
    }
    m_place = m_shared->newest.exchange(m_place, std::memory_order_acq_rel) & 3u;
    const auto &size = m_shared->sizes[m_place];
    if (m_place > 2 || size.width <= 0 || size.height <= 0 || size.width > MaxPixels / size.height)
    {
        return false; // Written by something else than BeginPicture()
    }
    picture = {m_shared->At(m_place), size.width, size.height};
    return true;
}
