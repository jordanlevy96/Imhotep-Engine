/** @file AudioManagerTests.cpp Music and sound effects, played silently: no sound card, no waiting. */

#include "controllers/AudioManager.h"
#include "controllers/Game.h"
#include "controllers/ScriptManager.h"
#include "support/LoggedTestMain.h"
#include "support/TestFiles.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    constexpr double Pi = 3.14159265358979323846;
    constexpr int Rate = AudioManager::SilentSampleRate;

    void Append(std::string &bytes, std::uint32_t value, int size)
    {
        for (int i = 0; i < size; ++i)
        {
            bytes.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
        }
    }

    /// 16-bit stereo WAV: a sine on the left and the same at half height on the right.
    void WriteTone(const std::filesystem::path &path, int frames, double hz, double height = 0.5)
    {
        std::string data;
        for (int i = 0; i < frames; ++i)
        {
            const double value = height * std::sin(2.0 * Pi * hz * i / Rate);
            Append(data, static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(value * 32767.0))), 2);
            Append(data, static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(value * 0.5 * 32767.0))), 2);
        }
        std::string wav = "RIFF";
        Append(wav, 36 + static_cast<std::uint32_t>(data.size()), 4);
        wav += "WAVEfmt ";
        Append(wav, 16, 4);
        Append(wav, 1, 2);        // PCM
        Append(wav, 2, 2);        // Channels
        Append(wav, Rate, 4);     // Frames per second
        Append(wav, Rate * 4, 4); // Bytes per second
        Append(wav, 4, 2);        // Bytes per frame
        Append(wav, 16, 2);       // Bits per sample
        wav += "data";
        Append(wav, static_cast<std::uint32_t>(data.size()), 4);
        WriteFile(path, wav + data);
    }

    float Loudest(const std::vector<float> &sound)
    {
        float loudest = 0.0f;
        for (const float value : sound)
        {
            loudest = std::max(loudest, std::abs(value));
        }
        return loudest;
    }

    struct SilentAudio
    {
        AudioManager &audio = AudioManager::GetInstance();
        TemporaryDirectory folder{"imhotep-audio"};
        std::string tone = (folder.Path() / "tone.wav").string();

        SilentAudio()
        {
            WriteTone(tone, Rate / 2, 440.0); // 220 whole waves, so its end meets its start
            audio.SetMasterVolume(1.0f);
            audio.SetMusicVolume(1.0f);
            audio.SetSFXVolume(1.0f);
            audio.SetMuted(false);
            REQUIRE(audio.Initialize(AudioOutput::Silent));
        }
        ~SilentAudio() { audio.Shutdown(); }

        std::vector<float> Play(double ms)
        {
            std::vector<float> sound;
            audio.Update(ms, &sound);
            return sound;
        }
    };
}

int main(int argc, char **argv)
{
    return RunLoggedTests(argc, argv, "audio_manager_tests.log");
}

TEST_CASE_FIXTURE(SilentAudio, "Music plays the file's exact sound and loops without a gap")
{
    REQUIRE(audio.PlayMusic(tone));
    CHECK(audio.IsMusicPlaying());

    const std::vector<float> sound = Play(1750.0); // Three and a half times through
    REQUIRE(sound.size() == static_cast<size_t>(Rate) * 7 / 4 * 2);
    float worst = 0.0f;
    size_t worstFrame = 0;
    for (size_t frame = 0; frame < sound.size() / 2; ++frame)
    {
        const float expected = static_cast<float>(0.5 * std::sin(2.0 * Pi * 440.0 * (frame % (Rate / 2)) / Rate));
        const float error = std::max(std::abs(sound[2 * frame] - expected), std::abs(sound[2 * frame + 1] - 0.5f * expected));
        if (error > worst)
        {
            worst = error;
            worstFrame = frame;
        }
    }
    CHECK_MESSAGE(worst < 0.001f, "frame ", worstFrame, " is off by ", worst);
    CHECK(audio.IsMusicPlaying());
}

TEST_CASE_FIXTURE(SilentAudio, "Pause is silent and resume carries on from the same place")
{
    REQUIRE(audio.PlayMusic(tone));
    Play(100.3);
    audio.PauseMusic();
    CHECK_FALSE(audio.IsMusicPlaying());
    CHECK(Loudest(Play(200.0)) == 0.0f);

    audio.ResumeMusic();
    CHECK(audio.IsMusicPlaying());
    const std::vector<float> resumed = Play(10.0);
    const int playedFrames = static_cast<int>(100.3 * Rate / 1000.0);
    REQUIRE(resumed.size() > 200);
    for (int frame = 0; frame < 100; ++frame)
    {
        const double expected = 0.5 * std::sin(2.0 * Pi * 440.0 * (playedFrames + frame) / Rate);
        REQUIRE_MESSAGE(resumed[2 * frame] == doctest::Approx(expected).epsilon(0.002), "frame ", frame);
    }
}

TEST_CASE_FIXTURE(SilentAudio, "Master and music volume multiply, and mute keeps them")
{
    REQUIRE(audio.PlayMusic(tone));
    CHECK(Loudest(Play(50.0)) == doctest::Approx(0.5).epsilon(0.01));

    audio.SetMasterVolume(0.5f);
    audio.SetMusicVolume(0.5f);
    CHECK(Loudest(Play(50.0)) == doctest::Approx(0.125).epsilon(0.01));

    audio.SetMuted(true);
    CHECK(Loudest(Play(50.0)) == 0.0f);
    CHECK_MESSAGE(audio.IsMusicPlaying(), "muted music should keep its place in the song");
    audio.SetMuted(false);
    CHECK(Loudest(Play(50.0)) == doctest::Approx(0.125).epsilon(0.01));
}

TEST_CASE_FIXTURE(SilentAudio, "Volumes stay within 0 and 1")
{
    audio.SetMusicVolume(4.0f);
    CHECK(audio.GetMusicVolume() == 1.0f);
    audio.SetMasterVolume(-1.0f);
    CHECK(audio.GetMasterVolume() == 0.0f);
    audio.SetSFXVolume(std::nanf(""));
    CHECK(audio.GetSFXVolume() == 0.0f);
}

TEST_CASE_FIXTURE(SilentAudio, "Sound effects play once, over music, at their own volume")
{
    audio.PlaySFX(tone);
    CHECK(Loudest(Play(100.0)) == doctest::Approx(0.5).epsilon(0.01));
    Play(500.0);
    CHECK_MESSAGE(Loudest(Play(100.0)) == 0.0f, "the effect should not loop");

    audio.SetSFXVolume(0.5f);
    audio.PlaySFX(tone);
    CHECK(Loudest(Play(100.0)) == doctest::Approx(0.25).epsilon(0.01));

    audio.SetMuted(true);
    CHECK(Loudest(Play(100.0)) == 0.0f);
}

TEST_CASE("The SFX volume set before start applies")
{
    AudioManager::GetInstance().Shutdown();
    AudioManager::GetInstance().SetSFXVolume(0.25f);
    AudioManager &audio = AudioManager::GetInstance();
    TemporaryDirectory folder{"imhotep-audio"};
    const std::string tone = (folder.Path() / "tone.wav").string();
    WriteTone(tone, Rate / 2, 440.0);
    audio.SetMasterVolume(1.0f);
    audio.SetMuted(false);
    REQUIRE(audio.Initialize(AudioOutput::Silent));
    audio.PlaySFX(tone);
    std::vector<float> sound;
    audio.Update(100.0, &sound);
    CHECK(Loudest(sound) == doctest::Approx(0.125).epsilon(0.01));
    audio.Shutdown();
}

TEST_CASE_FIXTURE(SilentAudio, "New music replaces the old, and stop ends it")
{
    const std::string quiet = (folder.Path() / "quiet.wav").string();
    WriteTone(quiet, Rate / 2, 440.0, 0.1);
    REQUIRE(audio.PlayMusic(tone));
    Play(50.0);
    REQUIRE(audio.PlayMusic(quiet));
    CHECK(Loudest(Play(50.0)) == doctest::Approx(0.1).epsilon(0.01));
    audio.StopMusic();
    CHECK_FALSE(audio.IsMusicPlaying());
    CHECK(Loudest(Play(50.0)) == 0.0f);
}

TEST_CASE_FIXTURE(SilentAudio, "A missing or broken file is refused and nothing plays")
{
    CHECK_FALSE(audio.PlayMusic((folder.Path() / "missing.wav").string()));
    const std::string broken = (folder.Path() / "broken.wav").string();
    WriteFile(broken, "this is not a sound");
    CHECK_FALSE(audio.PlayMusic(broken));
    audio.PlaySFX(broken);
    CHECK_FALSE(audio.IsMusicPlaying());
    CHECK(Loudest(Play(50.0)) == 0.0f);
}

TEST_CASE("Every call is safe while audio is off")
{
    AudioManager &audio = AudioManager::GetInstance();
    audio.Shutdown();
    CHECK_FALSE(audio.IsInitialized());
    CHECK_FALSE(audio.PlayMusic("nothing.wav"));
    audio.PlaySFX("nothing.wav");
    audio.PauseMusic();
    audio.ResumeMusic();
    audio.StopMusic();
    audio.Update(100.0);
    CHECK_FALSE(audio.IsMusicPlaying());
}

TEST_CASE("The default sound device starts and stops, also on a computer without one")
{
    AudioManager &audio = AudioManager::GetInstance();
    TemporaryDirectory folder{"imhotep-audio"};
    const std::string tone = (folder.Path() / "tone.wav").string();
    WriteTone(tone, Rate / 2, 440.0);
    audio.SetMuted(true); // On a computer with speakers this test stays quiet
    REQUIRE(audio.Initialize(AudioOutput::Device));
    CHECK(audio.PlayMusic(tone));
    CHECK(audio.IsMusicPlaying());
    audio.PauseMusic();
    CHECK_FALSE(audio.IsMusicPlaying());
    audio.Shutdown();
    audio.SetMuted(false);
}

TEST_CASE("ListPlayable: sorted, only formats that play, and a missing folder is empty")
{
    TemporaryDirectory folder{"imhotep-audio"};
    for (const char *name : {"b.MP3", "a.wav", "c.flac", "d.ogg", "notes.txt", ".gitkeep"})
    {
        WriteFile(folder.Path() / name, "x");
    }
    std::filesystem::create_directory(folder.Path() / "folder.wav");
    CHECK(AudioManager::ListPlayable(folder.Path().string()) == std::vector<std::string>{"a.wav", "b.MP3", "c.flac"});
    CHECK(AudioManager::ListPlayable((folder.Path() / "missing").string()).empty());
}

TEST_CASE_FIXTURE(SilentAudio, "VaporQube loops a dropped-in file and pauses it with the game")
{
    sol::state lua;
    lua.open_libraries(sol::lib::base, sol::lib::table, sol::lib::math, sol::lib::string);
    LuaBindings::RegisterFunctions(lua);
    lua.set_function("SetUIValue", [](const std::string &, sol::object) {});
    lua.set_function("RefreshUI", [] {});

    // A resource folder with the game's music folder in it
    const std::string oldResources = Game::GetInstance().conf.ResourcePath;
    Game::GetInstance().conf.ResourcePath = folder.Path().string() + "/";
    const std::filesystem::path musicFolder = folder.Path() / "games/vaporqube/audio/music";
    std::filesystem::create_directories(musicFolder);

    const std::string scripts = std::string(IMHOTEP_SOURCE_DIR) + "/res/games/vaporqube/scripts/";
    const auto load = [&](const char *name) { return lua.script_file(scripts + name).get<sol::table>(); };
    const auto start = [&]
    {
        sol::table music = load("GameMusic.lua");
        sol::table context = lua.create_table_with("audio", lua["Audio"]);
        const sol::protected_function_result result = music["init"].get<sol::protected_function>()(music, context);
        REQUIRE(result.valid());
        lua["SceneModules"] = lua.create_table_with("music", music);
    };

    start();
    CHECK_FALSE(audio.IsMusicPlaying()); // No file yet: silent, no error

    std::filesystem::copy_file(tone, musicFolder / "any name.wav");
    start();
    CHECK(audio.IsMusicPlaying());

    sol::table game = load("GameLogic.lua");
    const auto call = [&](const char *method)
    {
        const sol::protected_function_result result = game[method].get<sol::protected_function>()(game);
        REQUIRE_MESSAGE(result.valid(), std::string(method));
    };
    call("start");
    CHECK(audio.IsMusicPlaying());
    call("togglePause");
    CHECK_FALSE(audio.IsMusicPlaying());
    call("togglePause");
    CHECK(audio.IsMusicPlaying());
    for (const char *leavePause : {"start", "reset", "returnToMenu"})
    {
        call("start");
        call("pause");
        REQUIRE_FALSE(audio.IsMusicPlaying());
        call(leavePause);
        CHECK_MESSAGE(audio.IsMusicPlaying(), "after ", std::string(leavePause));
    }
    Game::GetInstance().conf.ResourcePath = oldResources;
}
