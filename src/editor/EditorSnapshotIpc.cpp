/** @file EditorSnapshotIpc.cpp Owner-thread snapshot and live-edit IPC implementation. */
#include "editor/EditorSnapshotIpc.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <locale>
#include <sstream>
#include <utility>

#ifndef _WIN32
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
#endif

struct EditorSnapshotIpc::PendingRequest
{
    std::mutex mutex;
    std::condition_variable ready;
    Request request;
    /// Set once the owner thread starts the handler; a claimed request is never timed out,
    /// so a client is not told an edit failed after the Editor applied it.
    bool claimed = false;
    bool complete = false;
    Reply reply;
};

namespace
{
    constexpr size_t MaxPendingRequests = 8;
    constexpr unsigned IoTimeoutMs = 1000;
    constexpr size_t MaxErrorBytes = 512;

#ifndef _WIN32
    bool IsStopping(std::mutex &mutex, bool &stopping)
    {
        std::lock_guard<std::mutex> lock(mutex);
        return stopping;
    }

    bool WaitForFd(int fd, short events, unsigned timeoutMs)
    {
        pollfd descriptor{fd, events, 0};
        int result;
        do
        {
            result = ::poll(&descriptor, 1, static_cast<int>(timeoutMs));
        } while (result < 0 && errno == EINTR);
        return result > 0 && (descriptor.revents & events) != 0;
    }

    bool SendAll(int fd, const std::string &bytes)
    {
        size_t sent = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(IoTimeoutMs);
        while (sent < bytes.size())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return false;
            }
            if (!WaitForFd(fd, POLLOUT, 100))
            {
                continue;
            }
#ifdef MSG_NOSIGNAL
            const ssize_t count = ::send(fd, bytes.data() + sent, bytes.size() - sent, MSG_NOSIGNAL);
#else
            const ssize_t count = ::send(fd, bytes.data() + sent, bytes.size() - sent, 0);
#endif
            if (count > 0)
            {
                sent += static_cast<size_t>(count);
            }
            else if (count < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
            {
                return false;
            }
        }
        return true;
    }

    bool ReceiveRequest(int fd, std::string &request, bool &oversized, std::mutex &mutex, bool &stopping)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(IoTimeoutMs);
        char buffer[32];
        while (true)
        {
            if (IsStopping(mutex, stopping) || std::chrono::steady_clock::now() >= deadline)
            {
                return false;
            }
            if (!WaitForFd(fd, POLLIN, 100))
            {
                continue;
            }
            const ssize_t count = ::recv(fd, buffer, sizeof(buffer), 0);
            if (count == 0)
            {
                return true;
            }
            if (count < 0)
            {
                if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                {
                    continue;
                }
                return false;
            }
            request.append(buffer, static_cast<size_t>(count));
            if (request.size() > EditorSnapshotIpc::MaxRequestBytes)
            {
                oversized = true;
                return true;
            }
        }
    }

    void SendError(int fd, std::string error)
    {
        error.resize(std::min(error.size(), MaxErrorBytes));
        SendAll(fd, "IMHOTEP_SNAPSHOT/1 ERROR " + std::to_string(error.size()) + "\n" + error);
    }

    bool SendSnapshot(int fd, const SceneSession::AuthoredSnapshot &snapshot)
    {
        YAML::Emitter emitter;
        emitter << snapshot.scene;
        if (!emitter.good())
        {
            SendError(fd, emitter.GetLastError());
            return false;
        }
        const std::string yaml = emitter.c_str();
        if (snapshot.documentIdentity.empty() || snapshot.documentIdentity.size() > 64 ||
            snapshot.path.size() > EditorSnapshotIpc::MaxPathBytes || yaml.size() > EditorSnapshotIpc::MaxSceneBytes)
        {
            SendError(fd, "snapshot exceeds local bridge limits");
            return false;
        }
        std::ostringstream header;
        header << "IMHOTEP_SNAPSHOT/1 OK " << snapshot.documentIdentity.size() << ' '
               << snapshot.revision << ' ' << (snapshot.dirty ? 1 : 0) << ' '
               << snapshot.path.size() << ' ' << yaml.size() << '\n';
        return SendAll(fd, header.str() + snapshot.documentIdentity + snapshot.path + yaml);
    }

    /// Data replies: "IMHOTEP_SNAPSHOT/1 DATA <type> <length>\n" then the payload bytes.
    bool SendData(int fd, const std::string &type, const std::string &data)
    {
        if ((type != "png" && type != "json") || data.empty() || data.size() > EditorSnapshotIpc::MaxDataBytes)
        {
            SendError(fd, "reply data exceeds local bridge limits");
            return false;
        }
        return SendAll(fd, "IMHOTEP_SNAPSHOT/1 DATA " + type + " " + std::to_string(data.size()) + "\n" + data);
    }
#endif
}

namespace
{
    /// Splits the next space-separated token; pos moves past the separator.
    bool NextToken(const std::string &line, size_t &pos, std::string &token)
    {
        if (pos > line.size())
        {
            return false;
        }
        size_t end = line.find(' ', pos);
        if (end == std::string::npos)
        {
            end = line.size();
        }
        token = line.substr(pos, end - pos);
        pos = end + 1;
        return !token.empty();
    }

    bool ParseRevision(const std::string &token, uint64_t &value)
    {
        const char *end = token.data() + token.size();
        const auto result = std::from_chars(token.data(), end, value);
        return result.ec == std::errc() && result.ptr == end;
    }

    bool ParseCoordinate(const std::string &token, double &value)
    {
        std::istringstream stream(token);
        stream.imbue(std::locale::classic());
        stream >> value;
        return stream && stream.peek() == std::char_traits<char>::eof() && std::isfinite(value);
    }
}

bool EditorSnapshotIpc::ParseRequest(const std::string &text, Request &request, std::string &error)
{
    if (text.empty() || text.back() != '\n')
    {
        error = "request must be one line ending in a newline";
        return false;
    }
    const std::string line = text.substr(0, text.size() - 1);
    for (const unsigned char character : line)
    {
        if (character < 0x20 || character == 0x7f)
        {
            error = "request must be one line without control characters";
            return false;
        }
    }
    Request parsed;
    if (line == "snapshot")
    {
        request = parsed;
        error.clear();
        return true;
    }
    if (line == "timing/1")
    {
        parsed.kind = Request::Kind::Timing;
        request = parsed;
        error.clear();
        return true;
    }
    if (line.rfind("capture/1 ", 0) == 0)
    {
        const std::string region = line.substr(10);
        if (region != "window" && region != "viewport")
        {
            error = "capture/1 needs 'window' or 'viewport'";
            return false;
        }
        parsed.kind = Request::Kind::Capture;
        parsed.region = region == "window" ? Request::Region::Window : Request::Region::Viewport;
        request = parsed;
        error.clear();
        return true;
    }
    size_t pos = 0;
    std::string version;
    std::string operation;
    std::string revision;
    if (!NextToken(line, pos, version) || version != "edit/1")
    {
        error = "expected 'snapshot', 'timing/1', 'capture/1' or an 'edit/1' request";
        return false;
    }
    if (!NextToken(line, pos, operation) || !NextToken(line, pos, parsed.documentIdentity) ||
        !NextToken(line, pos, revision))
    {
        error = "edit request needs an operation, document identity, and expected revision";
        return false;
    }
    if (parsed.documentIdentity.size() > 64 || !ParseRevision(revision, parsed.expectedRevision))
    {
        error = "edit request has an invalid document identity or revision";
        return false;
    }
    if (operation == "undo" || operation == "redo")
    {
        if (pos <= line.size())
        {
            error = "undo and redo take no arguments after the revision";
            return false;
        }
        parsed.kind = operation == "undo" ? Request::Kind::Undo : Request::Kind::Redo;
    }
    else if (operation == "set_position")
    {
        std::string coordinates[3];
        for (auto &coordinate : coordinates)
        {
            if (!NextToken(line, pos, coordinate))
            {
                error = "set_position needs x, y, z, and an object name";
                return false;
            }
        }
        if (!ParseCoordinate(coordinates[0], parsed.x) || !ParseCoordinate(coordinates[1], parsed.y) ||
            !ParseCoordinate(coordinates[2], parsed.z))
        {
            error = "set_position coordinates must be finite numbers";
            return false;
        }
        parsed.object = pos <= line.size() ? line.substr(pos) : std::string();
        if (parsed.object.empty() || parsed.object.size() > MaxObjectNameBytes)
        {
            error = "set_position needs an object name of at most 256 bytes";
            return false;
        }
        parsed.kind = Request::Kind::SetPosition;
    }
    else
    {
        error = "unknown edit operation";
        return false;
    }
    request = std::move(parsed);
    error.clear();
    return true;
}

EditorSnapshotIpc::~EditorSnapshotIpc()
{
    Stop();
}

bool EditorSnapshotIpc::Start(const std::string &endpoint, std::string &error)
{
#ifdef _WIN32
    (void)endpoint;
    error = "Editor snapshot IPC is not supported on Windows.";
    return false;
#else
    namespace fs = std::filesystem;
    const fs::path requested(endpoint);
    if (endpoint.empty() || !requested.is_absolute() || requested.filename().empty() ||
        requested != requested.lexically_normal())
    {
        error = "Snapshot endpoint must be an absolute socket path.";
        return false;
    }
    std::error_code pathError;
    const fs::path parent = requested.parent_path();
    const fs::path canonicalParent = fs::canonical(parent, pathError);
    if (pathError || canonicalParent != parent.lexically_normal())
    {
        error = "Snapshot endpoint parent must exist and must not traverse symlinks.";
        return false;
    }
    struct stat directoryInfo{};
    if (::lstat(parent.c_str(), &directoryInfo) != 0 || !S_ISDIR(directoryInfo.st_mode) ||
        directoryInfo.st_uid != ::geteuid() || (directoryInfo.st_mode & 0077) != 0 ||
        (directoryInfo.st_mode & 0700) != 0700)
    {
        error = "Snapshot endpoint parent must be an owner-only directory owned by this user.";
        return false;
    }
    struct stat existing{};
    if (::lstat(requested.c_str(), &existing) == 0 || errno != ENOENT)
    {
        error = "Snapshot endpoint already exists or cannot be checked; refusing to replace it.";
        return false;
    }
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::string endpointPath = requested.string();
    if (endpointPath.size() >= sizeof(address.sun_path))
    {
        error = "Snapshot endpoint path is too long for a Unix socket.";
        return false;
    }
    std::memcpy(address.sun_path, endpointPath.c_str(), endpointPath.size() + 1);
    const int socketFd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (socketFd < 0)
    {
        error = std::string("Could not create snapshot socket: ") + std::strerror(errno);
        return false;
    }
    const int bindResult = ::bind(socketFd, reinterpret_cast<sockaddr *>(&address), sizeof(address));
    if (bindResult != 0)
    {
        error = std::string("Could not bind snapshot socket: ") + std::strerror(errno);
        ::close(socketFd);
        return false;
    }
    struct stat socketInfo{};
    if (::lstat(endpointPath.c_str(), &socketInfo) != 0 || !S_ISSOCK(socketInfo.st_mode) ||
        socketInfo.st_uid != ::geteuid())
    {
        error = "Bound snapshot endpoint is not an owned socket.";
        ::close(socketFd);
        return false;
    }
    const dev_t socketDevice = socketInfo.st_dev;
    const ino_t socketInode = socketInfo.st_ino;
    const auto removeOwnedEndpoint = [&]()
    {
        struct stat current{};
        if (::lstat(endpointPath.c_str(), &current) == 0 && S_ISSOCK(current.st_mode) &&
            current.st_dev == socketDevice && current.st_ino == socketInode)
        {
            ::unlink(endpointPath.c_str());
        }
    };
    if (::chmod(endpointPath.c_str(), 0600) != 0 || ::listen(socketFd, 8) != 0)
    {
        error = std::string("Could not secure/listen on snapshot socket: ") + std::strerror(errno);
        ::close(socketFd);
        removeOwnedEndpoint();
        return false;
    }
    struct stat securedInfo{};
    if (::lstat(endpointPath.c_str(), &securedInfo) != 0 || !S_ISSOCK(securedInfo.st_mode) ||
        securedInfo.st_uid != ::geteuid() || securedInfo.st_dev != socketDevice ||
        securedInfo.st_ino != socketInode || (securedInfo.st_mode & 0077) != 0)
    {
        error = "Snapshot socket did not retain owner-only permissions.";
        ::close(socketFd);
        removeOwnedEndpoint();
        return false;
    }
#ifdef SO_NOSIGPIPE
    int noSignal = 1;
    ::setsockopt(socketFd, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
#endif
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_running || m_thread.joinable())
        {
            error = "Snapshot bridge is already running.";
            ::close(socketFd);
            removeOwnedEndpoint();
            return false;
        }
        m_endpoint = endpointPath;
        m_endpointDevice = static_cast<unsigned long long>(socketDevice);
        m_endpointInode = static_cast<unsigned long long>(socketInode);
        m_listenFd = socketFd;
        m_stopping = false;
        m_running = true;
    }
    try
    {
        m_thread = std::thread(&EditorSnapshotIpc::ListenLoop, this);
    }
    catch (const std::exception &exception)
    {
        error = exception.what();
        std::lock_guard<std::mutex> lock(m_mutex);
        m_running = false;
        m_stopping = true;
        m_listenFd = -1;
        ::close(socketFd);
        removeOwnedEndpoint();
        return false;
    }
    error.clear();
    return true;
#endif
}

size_t EditorSnapshotIpc::ProcessPending(const SnapshotProvider &provider)
{
    return ProcessPendingRequests([&](const Request &request, SceneSession::AuthoredSnapshot &snapshot,
                                      std::string &error)
    {
        if (request.kind != Request::Kind::Snapshot)
        {
            error = "this Editor accepts snapshot requests only";
            return false;
        }
        return provider && provider(snapshot, error);
    });
}

size_t EditorSnapshotIpc::ProcessPendingRequests(const RequestHandler &handler)
{
    return ProcessPendingReplies([&](const Request &request, Reply &reply)
    {
        if (request.kind == Request::Kind::Capture || request.kind == Request::Kind::Timing)
        {
            reply.error = "this Editor does not answer capture or timing requests";
            return false;
        }
        return handler && handler(request, reply.snapshot, reply.error);
    });
}

size_t EditorSnapshotIpc::ProcessPendingReplies(const ReplyHandler &handler)
{
    std::deque<std::shared_ptr<PendingRequest>> requests;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running || m_stopping)
        {
            return 0;
        }
        requests.swap(m_pending);
    }
    size_t processed = 0;
    for (const auto &request : requests)
    {
        {
            std::lock_guard<std::mutex> lock(request->mutex);
            if (request->complete)
            {
                continue;
            }
            request->claimed = true;
        }
        Reply reply;
        try
        {
            reply.success = handler && handler(request->request, reply);
            if (!reply.success && reply.error.empty())
            {
                reply.error = "Editor is stopped or no authored scene is open.";
            }
        }
        catch (const std::exception &exception)
        {
            reply.error = exception.what();
        }
        catch (...)
        {
            reply.error = "Snapshot provider failed.";
        }
        Complete(request, std::move(reply));
        ++processed;
    }
    return processed;
}

void EditorSnapshotIpc::Complete(const std::shared_ptr<PendingRequest> &request, Reply reply)
{
    {
        std::lock_guard<std::mutex> lock(request->mutex);
        if (request->complete)
        {
            return;
        }
        request->reply = std::move(reply);
        request->complete = true;
    }
    request->ready.notify_all();
}

void EditorSnapshotIpc::ListenLoop()
{
#ifndef _WIN32
    int listenFd = -1;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        listenFd = m_listenFd;
    }
    while (!IsStopping(m_mutex, m_stopping))
    {
        if (!WaitForFd(listenFd, POLLIN, 100))
        {
            continue;
        }
        const int clientFd = ::accept(listenFd, nullptr, nullptr);
        if (clientFd < 0)
        {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK || IsStopping(m_mutex, m_stopping))
            {
                continue;
            }
            continue;
        }
#ifdef SO_NOSIGPIPE
        int noSignal = 1;
        ::setsockopt(clientFd, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
#endif
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_stopping)
            {
                ::close(clientFd);
                break;
            }
            m_activeClientFd = clientFd;
        }
        HandleClient(clientFd);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_activeClientFd == clientFd)
            {
                m_activeClientFd = -1;
            }
            m_waitingRequest.reset();
        }
        ::close(clientFd);
    }
#endif
}

void EditorSnapshotIpc::HandleClient(int clientFd)
{
#ifndef _WIN32
    std::string command;
    bool oversized = false;
    if (!ReceiveRequest(clientFd, command, oversized, m_mutex, m_stopping))
    {
        return;
    }
    if (oversized)
    {
        SendError(clientFd, "request is oversized");
        return;
    }
    auto request = std::make_shared<PendingRequest>();
    std::string parseError;
    if (!ParseRequest(command, request->request, parseError))
    {
        SendError(clientFd, parseError);
        return;
    }
    std::string rejection;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stopping || !m_running)
        {
            rejection = "snapshot bridge is stopping";
        }
        else if (m_pending.size() >= MaxPendingRequests)
        {
            rejection = "snapshot request queue is full";
        }
        else
        {
            m_pending.push_back(request);
            m_waitingRequest = request;
        }
    }
    if (!rejection.empty())
    {
        SendError(clientFd, rejection);
        return;
    }
    Reply reply;
    bool timedOut = false;
    {
        std::unique_lock<std::mutex> lock(request->mutex);
        if (!request->ready.wait_for(lock, std::chrono::milliseconds(RequestTimeoutMs),
                                    [&]() { return request->complete; }))
        {
            if (request->claimed)
            {
                // The owner thread is applying it now; report what actually happened.
                request->ready.wait(lock, [&]() { return request->complete; });
            }
            else
            {
                timedOut = true;
                request->complete = true;
                request->reply.error = "timed out waiting for the Editor owner thread";
            }
        }
        reply = request->reply;
    }
    if (timedOut)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pending.erase(std::remove(m_pending.begin(), m_pending.end(), request), m_pending.end());
    }
    if (!reply.success)
    {
        SendError(clientFd, reply.error.empty() ? "snapshot request failed" : reply.error);
    }
    else if (!reply.dataType.empty())
    {
        SendData(clientFd, reply.dataType, reply.data);
    }
    else
    {
        SendSnapshot(clientFd, reply.snapshot);
    }
#endif
}

void EditorSnapshotIpc::Stop()
{
    std::deque<std::shared_ptr<PendingRequest>> pending;
    std::shared_ptr<PendingRequest> waiting;
    int listenFd = -1;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running && !m_thread.joinable())
        {
            return;
        }
        m_stopping = true;
        pending.swap(m_pending);
        waiting = m_waitingRequest;
        listenFd = m_listenFd;
#ifndef _WIN32
        if (listenFd >= 0)
        {
            ::shutdown(listenFd, SHUT_RDWR);
        }
#endif
    }
    Reply stopped;
    stopped.error = "snapshot bridge is stopping";
    for (const auto &request : pending)
    {
        Complete(request, stopped);
    }
    if (waiting)
    {
        Complete(waiting, stopped);
    }
    if (m_thread.joinable())
    {
        m_thread.join();
    }
    std::string endpoint;
    unsigned long long device = 0;
    unsigned long long inode = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        endpoint = m_endpoint;
        device = m_endpointDevice;
        inode = m_endpointInode;
        m_endpoint.clear();
        m_waitingRequest.reset();
        m_activeClientFd = -1;
        m_listenFd = -1;
        m_running = false;
    }
#ifndef _WIN32
    if (listenFd >= 0)
    {
        ::close(listenFd);
    }
    struct stat current{};
    if (!endpoint.empty() && ::lstat(endpoint.c_str(), &current) == 0 && S_ISSOCK(current.st_mode) &&
        static_cast<unsigned long long>(current.st_dev) == device &&
        static_cast<unsigned long long>(current.st_ino) == inode)
    {
        ::unlink(endpoint.c_str());
    }
#endif
}

bool EditorSnapshotIpc::IsRunning() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_running && !m_stopping;
}

size_t EditorSnapshotIpc::PendingRequestCount() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_pending.size();
}
