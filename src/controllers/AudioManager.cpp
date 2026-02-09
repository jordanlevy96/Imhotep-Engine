/**
 * @file AudioManager.cpp
 * @brief Singleton audio controller implementation using miniaudio
 * @lines ~200
 *
 * Purpose: Provides music streaming and SFX playback via miniaudio.
 * All methods no-op gracefully if audio initialization fails.
 *
 * Key functions:
 * - Initialize() - Create ma_engine + SFX sound group (line ~30, ~30 lines)
 * - Shutdown() - Release all audio resources (line ~60, ~25 lines)
 * - PlayMusic() - Stream music file with looping (line ~85, ~30 lines)
 * - StopMusic() - Stop and release current music (line ~115, ~15 lines)
 * - PauseMusic() / ResumeMusic() - Pause/resume control (line ~130, ~20 lines)
 * - PlaySFX() - Fire-and-forget sound effect (line ~150, ~15 lines)
 * - SetMasterVolume/SetMusicVolume/SetSFXVolume - Volume control (line ~165, ~30 lines)
 * - SetMuted() - Mute toggle (line ~195, ~10 lines)
 *
 * @note miniaudio manages its own audio thread. This file only calls into
 *       the miniaudio API from the main thread.
 */

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "controllers/AudioManager.h"
#include "util/Logger.h"

AudioManager::AudioManager() = default;

AudioManager::~AudioManager()
{
    Shutdown();
}

bool AudioManager::Initialize()
{
    if (m_initialized)
    {
        LOG_WARNING("AudioManager already initialized");
        return true;
    }

    m_engine = std::make_unique<ma_engine>();

    ma_engine_config engineConfig = ma_engine_config_init();
    ma_result result = ma_engine_init(&engineConfig, m_engine.get());
    if (result != MA_SUCCESS)
    {
        LOG_WARNING("AudioManager: Failed to initialize audio engine (error {}). Game will continue without audio.", static_cast<int>(result));
        m_engine.reset();
        return false;
    }

    // Create SFX sound group for volume routing
    m_sfxGroup = std::make_unique<ma_sound_group>();
    result = ma_sound_group_init(m_engine.get(), 0, nullptr, m_sfxGroup.get());
    if (result != MA_SUCCESS)
    {
        LOG_WARNING("AudioManager: Failed to create SFX sound group (error {})", static_cast<int>(result));
        m_sfxGroup.reset();
        // Continue without SFX group - SFX will play at engine volume
    }

    m_initialized = true;
    LOG_INFO("INIT - AudioManager: SUCCESS");
    return true;
}

void AudioManager::Shutdown()
{
    if (!m_initialized)
    {
        return;
    }

    // Stop and release music
    if (m_currentMusic)
    {
        ma_sound_uninit(m_currentMusic.get());
        m_currentMusic.reset();
    }

    // Release SFX group
    if (m_sfxGroup)
    {
        ma_sound_group_uninit(m_sfxGroup.get());
        m_sfxGroup.reset();
    }

    // Uninit engine
    if (m_engine)
    {
        ma_engine_uninit(m_engine.get());
        m_engine.reset();
    }

    m_initialized = false;
    LOG_INFO("SHUTDOWN - AudioManager");
}

void AudioManager::PlayMusic(const std::string &filePath)
{
    if (!m_initialized)
    {
        return;
    }

    // Stop existing music
    StopMusic();

    m_currentMusic = std::make_unique<ma_sound>();
    ma_result result = ma_sound_init_from_file(
        m_engine.get(),
        filePath.c_str(),
        MA_SOUND_FLAG_STREAM,
        nullptr, // no sound group for music (direct to engine)
        nullptr, // no fence
        m_currentMusic.get());

    if (result != MA_SUCCESS)
    {
        LOG_ERROR("AudioManager: Failed to load music '{}' (error {})", filePath, static_cast<int>(result));
        m_currentMusic.reset();
        return;
    }

    ma_sound_set_looping(m_currentMusic.get(), MA_TRUE);
    ApplyMusicVolume();
    ma_sound_start(m_currentMusic.get());

    LOG_INFO("AudioManager: Playing music '{}'", filePath);
}

void AudioManager::StopMusic()
{
    if (!m_initialized || !m_currentMusic)
    {
        return;
    }

    ma_sound_uninit(m_currentMusic.get());
    m_currentMusic.reset();
    LOG_DEBUG("AudioManager: Music stopped");
}

void AudioManager::PauseMusic()
{
    if (!m_initialized || !m_currentMusic)
    {
        return;
    }

    ma_sound_stop(m_currentMusic.get());
    LOG_DEBUG("AudioManager: Music paused");
}

void AudioManager::ResumeMusic()
{
    if (!m_initialized || !m_currentMusic)
    {
        return;
    }

    ma_sound_start(m_currentMusic.get());
    LOG_DEBUG("AudioManager: Music resumed");
}

void AudioManager::PlaySFX(const std::string &filePath)
{
    if (!m_initialized)
    {
        return;
    }

    // Fire-and-forget: miniaudio manages the lifetime of inline sounds
    ma_sound_group *group = m_sfxGroup ? m_sfxGroup.get() : nullptr;
    ma_result result = ma_engine_play_sound(m_engine.get(), filePath.c_str(), group);
    if (result != MA_SUCCESS)
    {
        LOG_ERROR("AudioManager: Failed to play SFX '{}' (error {})", filePath, static_cast<int>(result));
    }
}

void AudioManager::SetMasterVolume(float volume)
{
    m_masterVolume = volume;
    ApplyMusicVolume();
    ApplySFXVolume();
}

void AudioManager::SetMusicVolume(float volume)
{
    m_musicVolume = volume;
    ApplyMusicVolume();
}

void AudioManager::SetSFXVolume(float volume)
{
    m_sfxVolume = volume;
    ApplySFXVolume();
}

void AudioManager::SetMuted(bool muted)
{
    m_muted = muted;
    ApplyMusicVolume();
    ApplySFXVolume();
}

bool AudioManager::IsMusicPlaying() const
{
    if (!m_initialized || !m_currentMusic)
    {
        return false;
    }
    return ma_sound_is_playing(m_currentMusic.get());
}

void AudioManager::ApplyMusicVolume()
{
    if (!m_currentMusic)
    {
        return;
    }

    float effectiveVolume = m_muted ? 0.0f : m_masterVolume * m_musicVolume;
    ma_sound_set_volume(m_currentMusic.get(), effectiveVolume);
}

void AudioManager::ApplySFXVolume()
{
    if (!m_sfxGroup)
    {
        return;
    }

    float effectiveVolume = m_muted ? 0.0f : m_masterVolume * m_sfxVolume;
    ma_sound_group_set_volume(m_sfxGroup.get(), effectiveVolume);
}
