/**
 * @file AudioManager.h
 * @brief Singleton audio controller using miniaudio
 */

#pragma once

#include <memory>
#include <string>
#include <vector>

// Forward declarations (avoid including miniaudio.h in header)
// Note: ma_sound_group is a typedef for ma_sound in miniaudio, so we use ma_sound here
struct ma_engine;
struct ma_resource_manager;
struct ma_sound;

/// Where the mixed sound goes
enum class AudioOutput
{
    Device, ///< The default sound device
    Silent  ///< Nowhere: Update() plays the sound into a buffer, in step with the caller. For tests, captures and play runs
};

/**
 * @brief Singleton audio controller for music and SFX playback
 *
 * Uses miniaudio for cross-platform audio. Supports one music track
 * at a time (streamed, looped) and fire-and-forget SFX routed through
 * a sound group for volume control. Plays WAV, FLAC and MP3; the build has no OGG decoder.
 *
 * @note Call from the main thread. miniaudio mixes on its own thread.
 * @note Nothing plays if Initialize() failed or was not called. Volumes and mute are still kept.
 */
class AudioManager
{
public:
    /**
     * @brief Get singleton instance
     * @return Reference to AudioManager singleton
     */
    static AudioManager &GetInstance()
    {
        static AudioManager instance;
        return instance;
    }

    AudioManager(AudioManager const &) = delete;
    void operator=(AudioManager const &) = delete;

    /**
     * @brief Initialize audio engine
     * @return true if the engine started. A computer with no sound device also counts: it plays silently
     */
    bool Initialize(AudioOutput output = AudioOutput::Device);

    /**
     * @brief Shutdown audio engine and release all resources
     */
    void Shutdown();

    /**
     * @brief With AudioOutput::Silent, play the next realMs of sound; otherwise do nothing
     * @param mixed If given, receives the sound: SilentSampleRate frames a second, left and right interleaved
     */
    void Update(double realMs, std::vector<float> *mixed = nullptr);

    static constexpr unsigned int SilentSampleRate = 48000; ///< Frames per second with AudioOutput::Silent

    /**
     * @brief Files in a folder that can be played, sorted by name
     * @note Warns about each other file, so an unsupported format doesn't just stay quiet. A missing folder is empty
     */
    static std::vector<std::string> ListPlayable(const std::string &folder);

    /**
     * @brief Play a music file (streamed, looped)
     * @param filePath Full path to audio file (e.g., "../res/games/vaporqube/audio/music/theme.wav")
     * @return false if the file can't be played (logged as an error)
     * @note Stops any currently playing music first
     */
    bool PlayMusic(const std::string &filePath);

    /**
     * @brief Stop current music and release the sound resource
     */
    void StopMusic();

    /**
     * @brief Pause current music (can be resumed)
     */
    void PauseMusic();

    /**
     * @brief Resume paused music
     */
    void ResumeMusic();

    /**
     * @brief Play a sound effect (fire-and-forget)
     * @param filePath Full path to audio file (e.g., "../res/games/vaporqube/audio/sfx/click.wav")
     * @note Routed through SFX sound group for volume control
     */
    void PlaySFX(const std::string &filePath);

    /**
     * @brief Set master volume (affects both music and SFX)
     * @param volume Volume level, kept within 0.0 to 1.0
     */
    void SetMasterVolume(float volume);

    /**
     * @brief Set music volume (multiplied with master)
     * @param volume Volume level, kept within 0.0 to 1.0
     */
    void SetMusicVolume(float volume);

    /**
     * @brief Set SFX volume (multiplied with master)
     * @param volume Volume level, kept within 0.0 to 1.0
     */
    void SetSFXVolume(float volume);

    float GetMasterVolume() const { return m_masterVolume; }  ///< Get master volume (0.0-1.0)
    float GetMusicVolume() const { return m_musicVolume; }    ///< Get music volume (0.0-1.0)
    float GetSFXVolume() const { return m_sfxVolume; }        ///< Get SFX volume (0.0-1.0)

    /**
     * @brief Set muted state (silences all audio without changing volumes)
     * @param muted true to mute, false to unmute
     */
    void SetMuted(bool muted);

    bool IsMuted() const { return m_muted; }          ///< Check if audio is muted
    bool IsMusicPlaying() const;                       ///< Check if music is currently playing
    bool IsInitialized() const { return m_initialized; } ///< Check if audio engine is ready

private:
    AudioManager();
    ~AudioManager();

    /// Release everything Initialize() and playback created
    void Release();

    /// Apply effective volume to music sound (master * music, or 0 if muted)
    void ApplyMusicVolume();

    /// Apply effective volume to SFX group (master * sfx, or 0 if muted)
    void ApplySFXVolume();

    std::unique_ptr<ma_resource_manager> m_silentLoader; ///< Loads sounds without threads (Silent only)
    std::unique_ptr<ma_engine> m_engine;           ///< miniaudio engine instance
    std::unique_ptr<ma_sound> m_currentMusic;      ///< Currently playing music track
    std::unique_ptr<ma_sound> m_sfxGroup;          ///< Sound group for SFX volume routing (ma_sound_group == ma_sound)

    float m_masterVolume = 1.0f;  ///< Master volume multiplier
    float m_musicVolume = 0.7f;   ///< Music volume multiplier
    float m_sfxVolume = 1.0f;     ///< SFX volume multiplier
    bool m_muted = false;         ///< Global mute flag
    bool m_initialized = false;   ///< Audio engine initialization state
    AudioOutput m_output = AudioOutput::Device;
    double m_pendingFrames = 0.0; ///< Part of a frame left over from the last Update()
};
