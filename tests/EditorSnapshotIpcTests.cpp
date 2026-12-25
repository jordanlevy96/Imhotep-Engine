#include "editor/EditorSnapshotIpc.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

// Unix sockets only: on Windows this file has no test cases and passes.
#ifndef _WIN32
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

namespace
{
    struct TemporaryDirectory
    {
        std::filesystem::path path;
        TemporaryDirectory()
        {
            std::string pattern = (std::filesystem::temp_directory_path() / "imhotep-ipc-XXXXXX").string();
            std::vector<char> writable(pattern.begin(), pattern.end());
            writable.push_back('\0');
            char *created = ::mkdtemp(writable.data());
            if (!created)
            {
                throw std::runtime_error("mkdtemp failed");
            }
            path = std::filesystem::canonical(created);
            ::chmod(path.c_str(), 0700);
        }
        ~TemporaryDirectory()
        {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    };

    std::string Request(const std::filesystem::path &endpoint, const std::string &command)
    {
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0)
        {
            throw std::runtime_error("socket failed");
        }
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        const std::string path = endpoint.string();
        REQUIRE_MESSAGE(path.size() < sizeof(address.sun_path), "test endpoint path too long");
        std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
        if (::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0)
        {
            ::close(fd);
            throw std::runtime_error(std::string("connect failed: ") + std::strerror(errno));
        }
        size_t sent = 0;
        while (sent < command.size())
        {
            const ssize_t count = ::send(fd, command.data() + sent, command.size() - sent, 0);
            if (count <= 0)
            {
                ::close(fd);
                throw std::runtime_error("send failed");
            }
            sent += static_cast<size_t>(count);
        }
        ::shutdown(fd, SHUT_WR);
        std::string reply;
        char buffer[1024];
        while (true)
        {
            const ssize_t count = ::recv(fd, buffer, sizeof(buffer), 0);
            if (count == 0)
            {
                break;
            }
            if (count < 0)
            {
                ::close(fd);
                throw std::runtime_error("recv failed");
            }
            reply.append(buffer, static_cast<size_t>(count));
        }
        ::close(fd);
        return reply;
    }

    bool HasError(const std::string &reply)
    {
        return reply.rfind("IMHOTEP_SNAPSHOT/1 ERROR ", 0) == 0;
    }
}

TEST_CASE("Edit requests parse")
{
    using Kind = EditorSnapshotIpc::Request::Kind;
    EditorSnapshotIpc::Request request;
    std::string error;
    REQUIRE_MESSAGE(EditorSnapshotIpc::ParseRequest("snapshot\n", request, error), "snapshot request did not parse");
    CHECK_MESSAGE(request.kind == Kind::Snapshot, "snapshot request did not parse");
    REQUIRE_MESSAGE(EditorSnapshotIpc::ParseRequest("edit/1 set_position 3:7 12 1.5 -2 3e2 Big Rock\n", request, error),
                    "set_position did not parse: ", error);
    CHECK_MESSAGE(request.kind == Kind::SetPosition, "set_position fields parsed incorrectly");
    CHECK_MESSAGE(request.documentIdentity == "3:7", "set_position fields parsed incorrectly");
    CHECK_MESSAGE(request.expectedRevision == 12, "set_position fields parsed incorrectly");
    CHECK_MESSAGE(request.x == 1.5, "set_position fields parsed incorrectly");
    CHECK_MESSAGE(request.y == -2, "set_position fields parsed incorrectly");
    CHECK_MESSAGE(request.z == 300, "set_position fields parsed incorrectly");
    CHECK_MESSAGE(request.object == "Big Rock", "set_position fields parsed incorrectly");
    REQUIRE_MESSAGE(EditorSnapshotIpc::ParseRequest("edit/1 undo 3:7 4\n", request, error), "undo did not parse");
    CHECK_MESSAGE(request.kind == Kind::Undo, "undo did not parse");
    CHECK_MESSAGE(request.expectedRevision == 4, "undo did not parse");
    REQUIRE_MESSAGE(EditorSnapshotIpc::ParseRequest("edit/1 redo 3:7 0\n", request, error), "redo did not parse");
    CHECK_MESSAGE(request.kind == Kind::Redo, "redo did not parse");
    const char *rejected[] = {
        "snapshot",                                            // no newline
        "run-lua\n",                                           // unknown request
        "edit/2 undo 3:7 4\n",                                 // unknown version
        "edit/1 delete 3:7 4\n",                               // unknown operation
        "edit/1 undo 3:7\n",                                   // missing revision
        "edit/1 undo 3:7 -1\n",                                // negative revision
        "edit/1 undo 3:7 4 extra\n",                           // trailing argument
        "edit/1 set_position 3:7 4 1 2 3\n",                   // missing object name
        "edit/1 set_position 3:7 4 1 2 nan crate\n",           // non-finite coordinate
        "edit/1 set_position 3:7 4 1 2 3x crate\n",            // trailing characters
        "edit/1 set_position 3:7 4 1 2 3 cr\tate\n",           // control character
        "edit/1 set_position 3:7 4 1 2 3 a\nb\n",              // second line
    };
    for (const char *text : rejected)
    {
        CHECK_MESSAGE(!EditorSnapshotIpc::ParseRequest(text, request, error),
                      "malformed request accepted: ", std::string(text));
        CHECK_MESSAGE(!error.empty(), "malformed request accepted: ", std::string(text));
    }
    const std::string longName(EditorSnapshotIpc::MaxObjectNameBytes + 1, 'n');
    CHECK_MESSAGE(!EditorSnapshotIpc::ParseRequest("edit/1 set_position 3:7 4 1 2 3 " + longName + "\n", request, error),
                  "oversized object name accepted");
}

TEST_CASE("A snapshot is taken on the owner thread")
{
    TemporaryDirectory directory;
    const auto endpoint = directory.path / "editor.sock";
    EditorSnapshotIpc bridge;
    std::string error;
    REQUIRE_MESSAGE(bridge.Start(endpoint.string(), error), "bridge start failed: ", error);
    struct stat info{};
    REQUIRE_MESSAGE(::lstat(endpoint.c_str(), &info) == 0, "private socket was not created");
    CHECK_MESSAGE(S_ISSOCK(info.st_mode), "private socket was not created");
    CHECK_MESSAGE((info.st_mode & 0077) == 0, "socket permissions are not owner-only");

    auto call = std::async(std::launch::async, [&]() { return Request(endpoint, "snapshot\n"); });
    const auto ownerThread = std::this_thread::get_id();
    bool providerOnOwner = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (call.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready &&
           std::chrono::steady_clock::now() < deadline)
    {
        bridge.ProcessPending([&](SceneSession::AuthoredSnapshot &snapshot, std::string &)
        {
            providerOnOwner = std::this_thread::get_id() == ownerThread;
            snapshot.documentIdentity = "authored-scene-id";
            snapshot.path = "/project/res/scenes/test.yaml";
            snapshot.revision = 9;
            snapshot.dirty = true;
            snapshot.scene = YAML::Load("name: TestScene\nscene: {objects: []}\n");
            return true;
        });
    }
    const std::string reply = call.get();
    CHECK_MESSAGE(providerOnOwner, "snapshot provider did not run on owner thread");
    CHECK_MESSAGE(reply.rfind("IMHOTEP_SNAPSHOT/1 OK 17 9 1 ", 0) == 0, "snapshot metadata framing is invalid");
    CHECK_MESSAGE(reply == doctest::Contains("authored-scene-id/project/res/scenes/test.yaml"),
                  "snapshot identity/path not present");
    CHECK_MESSAGE(reply == doctest::Contains("name: TestScene"), "serialized scene payload is missing");
    bridge.Stop();
    CHECK_MESSAGE(!std::filesystem::exists(endpoint), "owned socket endpoint was not removed on stop");
}

TEST_CASE("Edits reach the handler and return the new revision")
{
    TemporaryDirectory directory;
    const auto endpoint = directory.path / "editor.sock";
    EditorSnapshotIpc bridge;
    std::string error;
    REQUIRE_MESSAGE(bridge.Start(endpoint.string(), error), "bridge start failed: ", error);

    // The snapshot-only entry point refuses edits.
    auto refused = std::async(std::launch::async, [&]() { return Request(endpoint, "edit/1 undo 1:1 3\n"); });
    while (refused.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready)
    {
        bridge.ProcessPending([](SceneSession::AuthoredSnapshot &, std::string &) { return true; });
    }
    CHECK_MESSAGE(HasError(refused.get()), "snapshot-only processing applied an edit");

    auto call = std::async(std::launch::async, [&]()
    {
        return Request(endpoint, "edit/1 set_position 1:1 3 4 5 6 crate\n");
    });
    EditorSnapshotIpc::Request seen;
    while (call.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready)
    {
        bridge.ProcessPendingRequests([&](const EditorSnapshotIpc::Request &request,
                                          SceneSession::AuthoredSnapshot &snapshot, std::string &)
        {
            seen = request;
            snapshot.documentIdentity = "1:1";
            snapshot.path = "/p.yaml";
            snapshot.revision = 4;
            snapshot.dirty = true;
            snapshot.scene = YAML::Load("name: Edited\n");
            return true;
        });
    }
    const std::string reply = call.get();
    CHECK_MESSAGE(seen.kind == EditorSnapshotIpc::Request::Kind::SetPosition,
                  "edit handler did not receive the parsed request");
    CHECK_MESSAGE(seen.object == "crate", "edit handler did not receive the parsed request");
    CHECK_MESSAGE(seen.expectedRevision == 3, "edit handler did not receive the parsed request");
    CHECK_MESSAGE(seen.z == 6, "edit handler did not receive the parsed request");
    CHECK_MESSAGE(reply.rfind("IMHOTEP_SNAPSHOT/1 OK 3 4 1 ", 0) == 0, "edit reply did not carry the new revision");

    auto rejected = std::async(std::launch::async, [&]() { return Request(endpoint, "edit/1 redo 1:1 2\n"); });
    while (rejected.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready)
    {
        bridge.ProcessPendingRequests([](const EditorSnapshotIpc::Request &, SceneSession::AuthoredSnapshot &,
                                         std::string &message)
        {
            message = "Scene revision conflict";
            return false;
        });
    }
    const std::string rejection = rejected.get();
    CHECK_MESSAGE(HasError(rejection), "handler rejection was not reported");
    CHECK_MESSAGE(rejection == doctest::Contains("revision conflict"), "handler rejection was not reported");
    bridge.Stop();
}

TEST_CASE("Capture and timing requests")
{
    using Kind = EditorSnapshotIpc::Request::Kind;
    using Region = EditorSnapshotIpc::Request::Region;
    EditorSnapshotIpc::Request request;
    std::string error;
    REQUIRE_MESSAGE(EditorSnapshotIpc::ParseRequest("capture/1 viewport\n", request, error),
                    "capture/1 viewport did not parse: ", error);
    CHECK_MESSAGE(request.kind == Kind::Capture, "capture/1 viewport did not parse: ", error);
    CHECK_MESSAGE(request.region == Region::Viewport, "capture/1 viewport did not parse: ", error);
    REQUIRE_MESSAGE(EditorSnapshotIpc::ParseRequest("capture/1 window\n", request, error),
                    "capture/1 window did not parse: ", error);
    CHECK_MESSAGE(request.kind == Kind::Capture, "capture/1 window did not parse: ", error);
    CHECK_MESSAGE(request.region == Region::Window, "capture/1 window did not parse: ", error);
    REQUIRE_MESSAGE(EditorSnapshotIpc::ParseRequest("timing/1\n", request, error), "timing/1 did not parse: ", error);
    CHECK_MESSAGE(request.kind == Kind::Timing, "timing/1 did not parse: ", error);
    CHECK_MESSAGE(!EditorSnapshotIpc::ParseRequest("capture/1 desktop\n", request, error), "unknown region parsed");
    CHECK_MESSAGE(!EditorSnapshotIpc::ParseRequest("capture/1\n", request, error), "capture without region parsed");
    CHECK_MESSAGE(!EditorSnapshotIpc::ParseRequest("timing/1 extra\n", request, error), "timing with arguments parsed");

    TemporaryDirectory directory;
    const auto endpoint = directory.path / "editor.sock";
    EditorSnapshotIpc bridge;
    REQUIRE_MESSAGE(bridge.Start(endpoint.string(), error), "bridge start failed: ", error);

    // Older handlers (snapshot and edit only) refuse data requests instead of sending a snapshot.
    auto refused = std::async(std::launch::async, [&]() { return Request(endpoint, "capture/1 window\n"); });
    while (refused.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready)
    {
        bridge.ProcessPendingRequests([](const EditorSnapshotIpc::Request &, SceneSession::AuthoredSnapshot &,
                                         std::string &) { return true; });
    }
    CHECK_MESSAGE(HasError(refused.get()), "snapshot handler answered a capture request");

    const std::string png("\x89PNG\r\n\x1a\nfake", 12);
    auto capture = std::async(std::launch::async, [&]() { return Request(endpoint, "capture/1 viewport\n"); });
    Region seenRegion = Region::Window;
    while (capture.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready)
    {
        bridge.ProcessPendingReplies([&](const EditorSnapshotIpc::Request &seen, EditorSnapshotIpc::Reply &reply)
        {
            seenRegion = seen.region;
            reply.dataType = "png";
            reply.data = png;
            return true;
        });
    }
    CHECK_MESSAGE(seenRegion == Region::Viewport, "capture handler did not get the region");
    CHECK_MESSAGE(capture.get() == "IMHOTEP_SNAPSHOT/1 DATA png 12\n" + png, "capture reply was not a png data frame");

    auto timing = std::async(std::launch::async, [&]() { return Request(endpoint, "timing/1\n"); });
    while (timing.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready)
    {
        bridge.ProcessPendingReplies([](const EditorSnapshotIpc::Request &, EditorSnapshotIpc::Reply &reply)
        {
            reply.dataType = "json";
            reply.data = "{}";
            return true;
        });
    }
    CHECK_MESSAGE(timing.get() == "IMHOTEP_SNAPSHOT/1 DATA json 2\n{}", "timing reply was not a json data frame");

    auto failed = std::async(std::launch::async, [&]() { return Request(endpoint, "capture/1 viewport\n"); });
    while (failed.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready)
    {
        bridge.ProcessPendingReplies([](const EditorSnapshotIpc::Request &, EditorSnapshotIpc::Reply &reply)
        {
            reply.dataType = "png";
            reply.error = "The scene viewport is not showing";
            return false;
        });
    }
    const std::string failure = failed.get();
    CHECK_MESSAGE(HasError(failure), "capture failure was not reported as an error");
    CHECK_MESSAGE(failure == doctest::Contains("not showing"), "capture failure was not reported as an error");
    bridge.Stop();
}

TEST_CASE("Malformed requests and a stopped Editor return errors")
{
    TemporaryDirectory directory;
    const auto endpoint = directory.path / "editor.sock";
    EditorSnapshotIpc bridge;
    std::string error;
    REQUIRE_MESSAGE(bridge.Start(endpoint.string(), error), "bridge start failed: ", error);
    auto malformed = std::async(std::launch::async, [&]() { return Request(endpoint, "run-lua\n"); });
    const auto malformedReply = malformed.get();
    CHECK_MESSAGE(HasError(malformedReply), "malformed command did not return an error");

    auto stopped = std::async(std::launch::async, [&]() { return Request(endpoint, "snapshot\n"); });
    while (stopped.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready)
    {
        bridge.ProcessPending([](SceneSession::AuthoredSnapshot &, std::string &message)
        {
            message = "Editor is stopped or has no scene open.";
            return false;
        });
    }
    CHECK_MESSAGE(HasError(stopped.get()), "stopped Editor provider did not return an error");
    bridge.Stop();
}

TEST_CASE("Timeouts and oversized requests return errors")
{
    TemporaryDirectory directory;
    const auto endpoint = directory.path / "editor.sock";
    EditorSnapshotIpc bridge;
    std::string error;
    REQUIRE_MESSAGE(bridge.Start(endpoint.string(), error), "bridge start failed: ", error);
    auto timeout = std::async(std::launch::async, [&]() { return Request(endpoint, "snapshot\n"); });
    CHECK_MESSAGE(HasError(timeout.get()), "request without owner-loop dispatch did not time out");
    auto oversized = std::async(std::launch::async, [&]() { return Request(endpoint, std::string(EditorSnapshotIpc::MaxRequestBytes + 16, 'x')); });
    CHECK_MESSAGE(HasError(oversized.get()), "oversized request was not rejected");
    bridge.Stop();
}

TEST_CASE("Unsafe endpoint paths are refused")
{
    TemporaryDirectory directory;
    EditorSnapshotIpc bridge;
    std::string error;
    CHECK_MESSAGE(!bridge.Start("relative.sock", error), "relative socket endpoint was accepted");
    CHECK_MESSAGE(!bridge.Start((directory.path / ".." / "traversal.sock").string(), error),
                  "non-normalized socket path was accepted");
    const auto unsafe = directory.path / "unsafe";
    std::filesystem::create_directory(unsafe);
    ::chmod(unsafe.c_str(), 0755);
    CHECK_MESSAGE(!bridge.Start((unsafe / "editor.sock").string(), error), "shared endpoint directory was accepted");
    const auto symlinkParent = directory.path / "linked";
    std::filesystem::create_directory_symlink(directory.path, symlinkParent);
    CHECK_MESSAGE(!bridge.Start((symlinkParent / "editor.sock").string(), error), "symlink parent was accepted");
    const auto existing = directory.path / "existing.sock";
    std::ofstream(existing) << "preserve";
    CHECK_MESSAGE(!bridge.Start(existing.string(), error), "existing endpoint collision was accepted");
}

TEST_CASE("Stopping fails the pending request")
{
    TemporaryDirectory directory;
    EditorSnapshotIpc bridge;
    std::string error;
    const auto endpoint = directory.path / "pending.sock";
    REQUIRE_MESSAGE(bridge.Start(endpoint.string(), error), "bridge start failed: ", error);
    auto pending = std::async(std::launch::async, [&]() { return Request(endpoint, "snapshot\n"); });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (bridge.PendingRequestCount() == 0 && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK_MESSAGE(bridge.PendingRequestCount() == 1, "request was not queued before shutdown");
    bridge.Stop();
    CHECK_MESSAGE(HasError(pending.get()), "shutdown did not fail the pending request");
    CHECK_MESSAGE(!std::filesystem::exists(endpoint), "shutdown left its endpoint behind");
}
#endif
