/**
 * @file AudioManager.cpp
 * @brief Singleton audio controller implementation using miniaudio
 */

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "controllers/AudioManager.h"
#include "util/Logger.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>

namespace
{
    float ClampVolume(float volume)
    {
        return std::isfinite(volume) ? std::clamp(volume, 0.0f, 1.0f) : 0.0f;
    }

    bool IsPlayable(const std::filesystem::path &file)
    {
        std::string extension = file.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return extension == ".wav" || extension == ".flac" || extension == ".mp3";
    }
}

AudioManager::AudioManager() = default;

AudioManager::~AudioManager()
{
    // Not Shutdown(): the logger may already be gone when static objects are destroyed.
    Release();
}

bool AudioManager::Initialize(AudioOutput output)
{
    if (m_initialized)
    {
        LOG_WARNING("AudioManager already initialized");
        return true;
    }

    m_output = output;
    m_pendingFrames = 0.0;
    ma_engine_config engineConfig = ma_engine_config_init();
    ma_result result = MA_SUCCESS;
    if (output == AudioOutput::Silent)
    {
        // No device and no threads, so the same calls always give the same sound.
        ma_resource_manager_config loaderConfig = ma_resource_manager_config_init();
        loaderConfig.decodedFormat = ma_format_f32;
        loaderConfig.decodedSampleRate = SilentSampleRate;
        loaderConfig.jobThreadCount = 0;
        loaderConfig.flags = MA_RESOURCE_MANAGER_FLAG_NO_THREADING;
        m_silentLoader = std::make_unique<ma_resource_manager>();
        result = ma_resource_manager_init(&loaderConfig, m_silentLoader.get());
        if (result != MA_SUCCESS)
        {
            m_silentLoader.reset();
        }
        engineConfig.pResourceManager = m_silentLoader.get();
        engineConfig.noDevice = MA_TRUE;
        engineConfig.channels = 2;
        engineConfig.sampleRate = SilentSampleRate;
    }

    if (result == MA_SUCCESS)
    {
        m_engine = std::make_unique<ma_engine>();
        result = ma_engine_init(&engineConfig, m_engine.get());
        if (result != MA_SUCCESS)
        {
            m_engine.reset();
        }
    }
    if (result != MA_SUCCESS)
    {
        LOG_WARNING("AudioManager: Failed to initialize audio engine (error {}). Game will continue without audio.", static_cast<int>(result));
        Release();
        return false;
    }
    if (output == AudioOutput::Device && ma_engine_get_device(m_engine.get())->pContext->backend == ma_backend_null)
    {
        LOG_WARNING("AudioManager: No sound device found. The game plays without sound.");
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
    ApplySFXVolume();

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
    Release();
    LOG_INFO("SHUTDOWN - AudioManager");
}

void AudioManager::Release()
{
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
    if (m_silentLoader)
    {
        ma_resource_manager_uninit(m_silentLoader.get());
        m_silentLoader.reset();
    }

    m_initialized = false;
}

void AudioManager::Update(double realMs, std::vector<float> *mixed)
{
    if (mixed)
    {
        mixed->clear();
    }
    if (!m_initialized || m_output != AudioOutput::Silent || !(realMs > 0.0))
    {
        return;
    }

    m_pendingFrames += realMs * SilentSampleRate / 1000.0;
    ma_uint64 frames = static_cast<ma_uint64>(m_pendingFrames);
    m_pendingFrames -= static_cast<double>(frames);
    float block[2 * 480];
    while (frames > 0)
    {
        // Load the next piece of streamed music before the mixer asks for it.
        while (ma_resource_manager_process_next_job(m_silentLoader.get()) == MA_SUCCESS)
        {
        }
        const ma_uint64 count = std::min<ma_uint64>(frames, 480);
        ma_engine_read_pcm_frames(m_engine.get(), block, count, nullptr);
        if (mixed)
        {
            mixed->insert(mixed->end(), block, block + 2 * count);
        }
        frames -= count;
    }
}

std::vector<std::string> AudioManager::ListPlayable(const std::string &folder)
{
    std::vector<std::string> files;
    std::error_code error;
    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        const std::filesystem::path &file = it->path();
        std::error_code ignored;
        if (!it->is_regular_file(ignored) || file.filename().string().front() == '.')
        {
            continue;
        }
        if (IsPlayable(file))
        {
            files.push_back(file.filename().string());
        }
        else
        {
            LOG_WARNING("AudioManager: Can't play '{}'. Use WAV, FLAC or MP3.", file.string());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

bool AudioManager::PlayMusic(const std::string &filePath)
{
    if (!m_initialized)
    {
        return false;
    }

    // Stop existing music
    StopMusic();

    m_currentMusic = std::make_unique<ma_sound>();
    ma_result result = ma_sound_init_from_file(
        m_engine.get(),
        filePath.c_str(),
        MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_PITCH, // Played exactly as recorded
        nullptr, // no sound group for music (direct to engine)
        nullptr, // no fence
        m_currentMusic.get());

    if (result != MA_SUCCESS)
    {
        LOG_ERROR("AudioManager: Failed to load music '{}' (error {})", filePath, static_cast<int>(result));
        m_currentMusic.reset();
        return false;
    }

    ma_sound_set_looping(m_currentMusic.get(), MA_TRUE);
    ApplyMusicVolume();
    ma_sound_start(m_currentMusic.get());

    LOG_INFO("AudioManager: Playing music '{}'", filePath);
    return true;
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
    m_masterVolume = ClampVolume(volume);
    ApplyMusicVolume();
    ApplySFXVolume();
}

void AudioManager::SetMusicVolume(float volume)
{
    m_musicVolume = ClampVolume(volume);
    ApplyMusicVolume();
}

void AudioManager::SetSFXVolume(float volume)
{
    m_sfxVolume = ClampVolume(volume);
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
