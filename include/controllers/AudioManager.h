/**
 * @file AudioManager.h
 * @brief Singleton audio controller using miniaudio
 * @lines ~120
 *
 * Quick-stats (Public API):
 * - Initialize() - Create audio engine and SFX group (line ~55)
 * - Shutdown() - Uninit all audio resources (line ~60)
 * - PlayMusic() - Stream music file with looping (line ~65)
 * - StopMusic() - Stop and release current music (line ~70)
 * - PauseMusic() / ResumeMusic() - Pause/resume music (line ~75)
 * - PlaySFX() - Fire-and-forget sound effect (line ~80)
 * - SetMasterVolume() / SetMusicVolume() / SetSFXVolume() - Volume control (line ~85)
 * - SetMuted() / IsMuted() - Mute toggle (line ~95)
 * - IsMusicPlaying() - Check if music is active (line ~100)
 * - IsInitialized() - Check if audio engine is ready (line ~105)
 *
 * Implementation: See src/controllers/AudioManager.cpp
 *
 * @note miniaudio manages its own audio thread internally.
 *       All public methods are safe to call from the main thread.
 * @note Non-fatal: if audio device is unavailable, all methods no-op gracefully.
 */

#pragma once

#include <memory>
#include <string>

// Forward declarations (avoid including miniaudio.h in header)
// Note: ma_sound_group is a typedef for ma_sound in miniaudio, so we use ma_sound here
struct ma_engine;
struct ma_sound;

/**
 * @brief Singleton audio controller for music and SFX playback
 *
 * Uses miniaudio for cross-platform audio. Supports one music track
 * at a time (streamed, looped) and fire-and-forget SFX routed through
 * a sound group for volume control.
 *
 * @note All methods no-op if Initialize() failed or was not called.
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
     * @return true if audio device was created successfully
     * @note Non-fatal: returns false if device unavailable, game continues without audio
     */
    bool Initialize();

    /**
     * @brief Shutdown audio engine and release all resources
     */
    void Shutdown();

    /**
     * @brief Play a music file (streamed, looped)
     * @param filePath Full path to audio file (e.g., "../res/audio/music/theme.ogg")
     * @note Stops any currently playing music first
     */
    void PlayMusic(const std::string &filePath);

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
     * @param filePath Full path to audio file (e.g., "../res/audio/sfx/click.wav")
     * @note Routed through SFX sound group for volume control
     */
    void PlaySFX(const std::string &filePath);

    /**
     * @brief Set master volume (affects both music and SFX)
     * @param volume Volume level 0.0 to 1.0
     */
    void SetMasterVolume(float volume);

    /**
     * @brief Set music volume (multiplied with master)
     * @param volume Volume level 0.0 to 1.0
     */
    void SetMusicVolume(float volume);

    /**
     * @brief Set SFX volume (multiplied with master)
     * @param volume Volume level 0.0 to 1.0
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

    /// Apply effective volume to music sound (master * music, or 0 if muted)
    void ApplyMusicVolume();

    /// Apply effective volume to SFX group (master * sfx, or 0 if muted)
    void ApplySFXVolume();

    std::unique_ptr<ma_engine> m_engine;           ///< miniaudio engine instance
    std::unique_ptr<ma_sound> m_currentMusic;      ///< Currently playing music track
    std::unique_ptr<ma_sound> m_sfxGroup;          ///< Sound group for SFX volume routing (ma_sound_group == ma_sound)

    float m_masterVolume = 1.0f;  ///< Master volume multiplier
    float m_musicVolume = 0.7f;   ///< Music volume multiplier
    float m_sfxVolume = 1.0f;     ///< SFX volume multiplier
    bool m_muted = false;         ///< Global mute flag
    bool m_initialized = false;   ///< Audio engine initialization state
};
