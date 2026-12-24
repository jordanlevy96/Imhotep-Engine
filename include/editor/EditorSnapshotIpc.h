/** @file EditorSnapshotIpc.h Owner-thread Unix socket service for Editor snapshots and live edits. */
#pragma once

#include "editor/SceneSession.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

/** Owns one listener thread and socket; queues at most eight requests of up to MaxRequestBytes. */
class EditorSnapshotIpc
{
public:
    /// One parsed client request. Edits name the document and revision they expect, so a
    /// stale client is rejected instead of overwriting newer Editor changes.
    struct Request
    {
        enum class Kind
        {
            Snapshot,
            SetPosition,
            Undo,
            Redo,
            Capture, ///< Screenshot of the Editor window or its scene viewport (PNG reply)
            Timing   ///< Recent per-system frame timings (JSON reply)
        };
        /// What a Capture request covers.
        enum class Region
        {
            Window,
            Viewport
        };
        Kind kind = Kind::Snapshot;
        std::string documentIdentity;
        uint64_t expectedRevision = 0;
        std::string object;
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
        Region region = Region::Viewport;
    };

    /// Parses one request line. Formats (each ends in a newline):
    ///   snapshot
    ///   edit/1 set_position <identity> <revision> <x> <y> <z> <object name to end of line>
    ///   edit/1 undo <identity> <revision>
    ///   edit/1 redo <identity> <revision>
    ///   capture/1 <window|viewport>
    ///   timing/1
    static bool ParseRequest(const std::string &text, Request &request, std::string &error);

    /// A successful reply carries either a snapshot or, when dataType is set, a data payload.
    struct Reply
    {
        bool success = false;
        SceneSession::AuthoredSnapshot snapshot;
        std::string dataType; ///< "png" or "json"; empty for snapshot replies
        std::string data;     ///< Payload bytes for dataType
        std::string error;
    };

    /// Invoked by ProcessPending() on the Editor owner thread.
    using SnapshotProvider = std::function<bool(SceneSession::AuthoredSnapshot &, std::string &)>;
    /// Invoked by ProcessPendingRequests() on the Editor owner thread. On success it fills the
    /// snapshot taken after the request was applied.
    using RequestHandler = std::function<bool(const Request &, SceneSession::AuthoredSnapshot &, std::string &)>;
    /// Like RequestHandler, but fills the whole reply, so it can answer with data (Capture, Timing).
    using ReplyHandler = std::function<bool(const Request &, Reply &)>;

    EditorSnapshotIpc() = default;
    EditorSnapshotIpc(const EditorSnapshotIpc &) = delete;
    EditorSnapshotIpc &operator=(const EditorSnapshotIpc &) = delete;
    ~EditorSnapshotIpc();

    /// Requires an absolute normalized path in an existing owner-only directory.
    /// Refuses to replace an existing endpoint.
    bool Start(const std::string &endpoint, std::string &error);

    /// Call on the Editor owner thread; returns the number of completed requests.
    /// Snapshot-only: edit requests are answered with an error.
    size_t ProcessPending(const SnapshotProvider &provider);
    /// Call on the Editor owner thread; the handler answers snapshots and applies edits.
    size_t ProcessPendingRequests(const RequestHandler &handler);
    /// Call on the Editor owner thread; the handler fills each reply, data replies included.
    size_t ProcessPendingReplies(const ReplyHandler &handler);
    /// Joins the listener and removes only the endpoint this instance owns.
    void Stop();
    bool IsRunning() const;
    size_t PendingRequestCount() const;

    static constexpr size_t MaxRequestBytes = 512;
    static constexpr size_t MaxObjectNameBytes = 256;
    static constexpr size_t MaxSceneBytes = 2 * 1024 * 1024;
    static constexpr size_t MaxPathBytes = 4096;
    static constexpr size_t MaxDataBytes = 32 * 1024 * 1024;
    static constexpr unsigned RequestTimeoutMs = 1500;

private:
    struct PendingRequest;
    void ListenLoop();
    void HandleClient(int clientFd);
    void Complete(const std::shared_ptr<PendingRequest> &request, Reply reply);

    mutable std::mutex m_mutex;
    std::deque<std::shared_ptr<PendingRequest>> m_pending;
    std::shared_ptr<PendingRequest> m_waitingRequest;
    std::thread m_thread;
    std::string m_endpoint;
    int m_listenFd = -1;
    int m_activeClientFd = -1;
    bool m_running = false;
    bool m_stopping = false;
    unsigned long long m_endpointDevice = 0;
    unsigned long long m_endpointInode = 0;
};
