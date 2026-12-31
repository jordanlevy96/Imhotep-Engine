/** @file ViewLinkTests.cpp Both ends of the connection between the editor and a game in its view, in one process. */
#include "util/ViewLink.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <thread>
#include <unistd.h>

using Type = ViewMessage::Type;

namespace
{
    struct BothEnds
    {
        ViewLink editor;
        ViewLink game;

        BothEnds()
        {
            std::string error;
            REQUIRE_MESSAGE(editor.Open(error), error);
            // The game's process gets copies of the handles too.
            REQUIRE_MESSAGE(game.Join(dup(editor.GetMemory()), dup(editor.GetOtherEnd()), error), error);
            editor.CloseOtherEnd();
        }

        void Draw(int width, int height, std::uint8_t value)
        {
            std::uint8_t *pixels = game.BeginPicture(width, height);
            REQUIRE(pixels);
            std::fill_n(pixels, static_cast<size_t>(width) * height * 4, value);
            game.EndPicture();
        }
    };
}

TEST_CASE_FIXTURE(BothEnds, "The editor takes the newest finished picture, once")
{
    ViewLink::Picture picture;
    CHECK_FALSE(editor.TakePicture(picture));
    Draw(4, 2, 1);
    Draw(6, 3, 2);
    REQUIRE(editor.TakePicture(picture));
    CHECK(picture.width == 6);
    CHECK(picture.height == 3);
    CHECK(picture.pixels[6 * 3 * 4 - 1] == 2);
    CHECK_FALSE(editor.TakePicture(picture));

    // What the editor has stays as it is, however many follow.
    for (std::uint8_t value = 3; value < 9; ++value)
    {
        Draw(6, 3, value);
        CHECK(picture.pixels[0] == 2);
    }
    REQUIRE(editor.TakePicture(picture));
    CHECK(picture.pixels[0] == 8);
}

TEST_CASE_FIXTURE(BothEnds, "No picture is seen half done")
{
    constexpr int width = 64;
    constexpr int height = 64;
    std::thread drawing([&]
    {
        for (int i = 0; i < 4000; ++i)
        {
            std::fill_n(game.BeginPicture(width, height), width * height * 4, static_cast<std::uint8_t>(i));
            game.EndPicture();
        }
    });
    int torn = 0;
    for (int i = 0; i < 4000; ++i)
    {
        ViewLink::Picture picture;
        if (editor.TakePicture(picture))
        {
            const auto *end = picture.pixels + width * height * 4;
            torn += std::count(picture.pixels, end, picture.pixels[0]) != end - picture.pixels;
        }
    }
    drawing.join();
    CHECK(torn == 0);
}

TEST_CASE_FIXTURE(BothEnds, "A picture that doesn't fit is refused")
{
    CHECK(game.BeginPicture(0, 10) == nullptr);
    CHECK(game.BeginPicture(ViewLink::MaxPixels, 2) == nullptr);
    CHECK(game.BeginPicture(6144, 3456) != nullptr);
}

TEST_CASE_FIXTURE(BothEnds, "Messages arrive whole and in order, also when the other side is slow")
{
    CHECK(editor.Receive().empty());
    CHECK_FALSE(game.Wait(0));
    ViewMessage key(Type::Key, "SPACE");
    key.action = 1;
    editor.Send(key);
    CHECK(game.Wait(1000));
    auto got = game.Receive();
    REQUIRE(got.size() == 1);
    CHECK(got[0].type == Type::Key);
    CHECK(got[0].action == 1);
    CHECK(std::string(got[0].text) == "SPACE");

    // More than the socket takes at once: nothing is lost but what may be.
    constexpr int many = 20000;
    for (int i = 0; i < many; ++i)
    {
        ViewMessage button(Type::MouseButton);
        button.code = i;
        editor.Send(button);
        editor.Send(ViewMessage(Type::Next), true);
    }
    int next = 0;
    int asked = 0;
    for (int round = 0; round < 10000 && next < many; ++round)
    {
        for (const auto &message : game.Receive())
        {
            asked += message.type == Type::Next;
            if (message.type == Type::MouseButton)
            {
                REQUIRE(message.code == next);
                ++next;
            }
        }
        editor.Send(ViewMessage(Type::Next), true);
    }
    CHECK(next == many);
    CHECK(asked > 0);
    CHECK(asked < many);
}

TEST_CASE_FIXTURE(BothEnds, "What didn't fit follows without another message")
{
    constexpr int many = 20000;
    for (int i = 0; i < many; ++i)
    {
        game.Send(ViewMessage(Type::Error, "wrong"));
    }
    size_t heard = 0;
    for (int round = 0; round < 10000 && heard < many; ++round)
    {
        heard += editor.Receive().size();
        CHECK(game.Receive().empty());
    }
    CHECK(heard == many);
}

TEST_CASE_FIXTURE(BothEnds, "Each side hears the last words of the other, and that it is gone")
{
    game.Send(ViewMessage(Type::Error, std::string(1000, 'x')));
    game.Close();
    CHECK(editor.Wait(1000));
    const auto words = editor.Receive();
    REQUIRE(words.size() == 1);
    CHECK(std::string(words[0].text) == std::string(sizeof(ViewMessage::text) - 1, 'x'));
    CHECK_FALSE(editor.IsOpen());
    editor.Send(ViewMessage(Type::Next)); // Goes nowhere, and doesn't end this process.
}

TEST_CASE("A long text isn't cut in the middle of a letter")
{
    const size_t room = sizeof(ViewMessage::text) - 1;
    const ViewMessage message(Type::Error, std::string(room - 1, 'x') + "\xC3\xA9");
    CHECK(std::string(message.text) == std::string(room - 1, 'x'));
}

TEST_CASE("Joining something else than an editor fails with a reason")
{
    ViewLink link;
    std::string error;
    CHECK_FALSE(link.Join(1000, 1001, error));
    CHECK(error != "");
}
