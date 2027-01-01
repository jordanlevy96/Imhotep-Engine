/** @file ViewLink.h What joins the editor to a game that plays in its view: a picture in shared memory, and messages. */
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

/// One message between the editor and the game. Both are built together, so it goes over as it is in memory.
struct ViewMessage
{
    enum class Type : std::int32_t
    {
        // From the editor to the game
        Resize, ///< x, y: the size of the picture in pixels; z: pixels per window unit
        Next,   ///< The editor starts a frame and has room for the game's next picture
        Pause,
        Resume,
        Tick,  ///< While paused: go on for one tick
        Close, ///< As if the player closed the window
        Key,    ///< text: WindowManager::KeyName(); action, mods as in InputEvent. Releases come too.
        Text,   ///< text: what was typed
        Cursor, ///< x, y in window units, as in the next two
        MouseButton, ///< code: MouseButtons; action, mods
        Scroll,      ///< x, y: how far
        Watch,       ///< text: an object whose values the editor wants from now on, or none; code: the editor's number for this
        SetValue,    ///< text: "key=value" for the watched object

        // From the game to the editor
        Error, ///< text: an error that the game logged
        Value, ///< text: "key=value" of the watched object; action: LiveValue::Kind; code: as in Watch
        Gone   ///< The game has no such object, or no such value any more; text: the key, or nothing for the object; code: as in Watch
    };

    Type type = Type::Next;
    std::int32_t code = 0;
    std::int32_t action = 0;
    std::int32_t mods = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    char text[228] = {}; ///< Ends in a zero

    static constexpr size_t MaxText = sizeof(text) - 1; ///< The longest text that arrives whole

    ViewMessage() = default;
    explicit ViewMessage(Type kind) : type(kind) {}
    ViewMessage(Type kind, const std::string &words); ///< Cuts what doesn't fit
};

/**
 * @brief One end of the connection between the editor and the game in its view
 *
 * The editor calls Open(), starts the game's process with the two handles for the other end, and then calls
 * CloseOtherEnd(). The game calls Join() with them. When one of the two is gone, also after a crash, IsOpen() turns false
 * for the other.
 *
 * The picture has three places in the shared memory: one that the game draws into, one that the editor reads, and the
 * newest finished one between them. So neither waits for the other, and no picture is seen half done.
 *
 * macOS and Linux only; elsewhere Open() and Join() say so.
 *
 * @note Send() can be called from any thread, everything else from one.
 */
class ViewLink
{
public:
    /// Pixels of 4 bytes, bottom row first, as OpenGL has them
    struct Picture
    {
        const std::uint8_t *pixels = nullptr;
        int width = 0;
        int height = 0;
    };

    /// Room for this many pixels in one picture. Memory is only used for as many as a picture has.
    static constexpr int MaxPixels = 6144 * 3456;

    ViewLink() = default;
    ~ViewLink() { Close(); }
    ViewLink(const ViewLink &) = delete;
    ViewLink &operator=(const ViewLink &) = delete;

    // The editor's end
    bool Open(std::string &error);
    int GetMemory() const { return m_memory; }     ///< Handle to pass to Join()
    int GetOtherEnd() const { return m_otherEnd; } ///< The other one
    void CloseOtherEnd();

    // The game's end
    bool Join(int memory, int socket, std::string &error);

    void Close();
    bool IsOpen() const { return m_open; }

    /**
     * @brief Hands over a message, or keeps it until the other side has room
     * @param droppable Leave it out when earlier ones still wait, because a newer one like it will follow
     */
    void Send(const ViewMessage &message, bool droppable = false);

    /// Everything that has arrived, oldest first, also what came just before the other side was gone. Doesn't wait.
    std::vector<ViewMessage> Receive();

    /// Waits until something arrives or the other side is gone. False if neither happens in time.
    bool Wait(int milliseconds);

    /// Where to put the next picture, or nullptr if that size doesn't fit. EndPicture() makes it the newest one.
    std::uint8_t *BeginPicture(int width, int height);
    void EndPicture();

    /// Takes the newest picture, which stays as it is until the next call. False if there is no newer one than before.
    bool TakePicture(Picture &picture);

private:
    struct Shared;

    bool Map(std::string &error);
    void Flush(); ///< With m_sendMutex locked

    Shared *m_shared = nullptr;
    int m_memory = -1;
    int m_socket = -1;
    int m_otherEnd = -1;
    std::atomic<bool> m_open{false};
    unsigned m_place = 0; ///< The picture that is this side's own
    std::mutex m_sendMutex;
    std::string m_waiting; ///< Bytes to send
    std::string m_arrived; ///< Part of a message
};
