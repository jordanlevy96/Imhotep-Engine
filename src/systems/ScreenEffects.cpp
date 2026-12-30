/** @file ScreenEffects.cpp Loads effect shaders and passes the picture from one to the next. */

#include "systems/ScreenEffects.h"
#include "controllers/Game.h"
#include "systems/FullScreenPass.h"
#include "util/Logger.h"
#include "util/Shader.h"
#include "util/ShaderSettings.h"

#include <algorithm>
#include <exception>

namespace
{
    /// What the scene gives a setting, or what the shader starts with
    float Value(const SceneEffect &effect, const ShaderSetting &setting, const std::string &key)
    {
        const auto given = effect.settings.find(key);
        return given != effect.settings.end() ? given->second : setting.start.at(key);
    }

    void SendSettings(const Shader &shader, const SceneEffect &effect, const std::vector<ShaderSetting> &settings)
    {
        for (const ShaderSetting &setting : settings)
        {
            const auto value = [&](const char *channel) { return Value(effect, setting, setting.name + channel); };
            switch (setting.type)
            {
            case ShaderSetting::Type::Number:
                shader.SetFloat(setting.name, value(""));
                break;
            case ShaderSetting::Type::Whole:
            case ShaderSetting::Type::Switch:
                shader.SetInt(setting.name, static_cast<int>(value("")));
                break;
            case ShaderSetting::Type::Color:
                shader.SetVec3(setting.name, value(".r"), value(".g"), value(".b"));
                break;
            }
        }
    }

    GlowSettings ToGlow(const SceneEffect &effect, const std::vector<ShaderSetting> &settings)
    {
        GlowSettings glow;
        for (const ShaderSetting &setting : settings)
        {
            float *field = setting.name == "strength" ? &glow.strength
                         : setting.name == "threshold" ? &glow.threshold
                         : setting.name == "size" ? &glow.size : nullptr;
            if (field)
            {
                *field = Value(effect, setting, setting.name);
            }
        }
        return glow;
    }
}

ScreenEffects::ScreenEffects(const ResourceFolders &resources) : m_resources(resources)
{
}

ScreenEffects::~ScreenEffects() = default;

bool ScreenEffects::AnyOn(const std::vector<SceneEffect> &effects)
{
    return std::any_of(effects.begin(), effects.end(), [](const SceneEffect &effect) { return effect.enabled; });
}

bool ScreenEffects::Draw(GLuint picture, int x, int y, int width, int height, const std::vector<SceneEffect> &effects,
                         float seconds)
{
    if (width <= 0 || height <= 0 || !AnyOn(effects))
    {
        return false;
    }
    const FullScreenPass previous;
    struct Step
    {
        const SceneEffect *asked;
        const Effect *effect;
    };
    std::vector<Step> steps;
    for (const SceneEffect &asked : effects)
    {
        const Effect *effect = asked.enabled ? Find(asked) : nullptr;
        if (effect && (asked.name != SceneEffect::Bloom || ToGlow(asked, effect->settings).IsOn()))
        {
            steps.push_back({&asked, effect});
        }
    }
    if (steps.empty() || (steps.size() > 1 && !Resize(width, height)))
    {
        return false;
    }
    if (m_emptyVao == 0)
    {
        glGenVertexArrays(1, &m_emptyVao);
        glGenSamplers(1, &m_smooth);
        glSamplerParameteri(m_smooth, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glSamplerParameteri(m_smooth, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(m_smooth, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(m_smooth, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    for (size_t i = 0; i < steps.size(); ++i)
    {
        const auto &[asked, effect] = steps[i];
        const bool last = i + 1 == steps.size();
        const int toX = last ? x : 0;
        const int toY = last ? y : 0;
        glBindFramebuffer(GL_FRAMEBUFFER, last ? previous.DrawFramebuffer() : m_framebuffers[i % 2]);
        effect->shader->Use();
        effect->shader->SetFloat("time", seconds);
        SendSettings(*effect->shader, *asked, effect->settings);
        if (asked->name == SceneEffect::Bloom)
        {
            if (!m_glow.Draw(picture, toX, toY, width, height, ToGlow(*asked, effect->settings), *effect->shader))
            {
                m_effects[asked->name].shader.reset();
                Fail(asked->name, "its blurs can't be drawn here; the log says why");
                return false; // Without effects this once, and without this one from the next frame on.
            }
        }
        else
        {
            glViewport(toX, toY, width, height);
            glBindVertexArray(m_emptyVao);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, picture);
            glBindSampler(0, m_smooth);
            effect->shader->SetInt("picture", 0);
            FullScreenPass::Draw();
            glBindSampler(0, 0);
        }
        picture = last ? 0 : m_pictures[i % 2];
    }
    return true;
}

const ScreenEffects::Effect *ScreenEffects::Find(const SceneEffect &asked)
{
    const auto known = m_effects.find(asked.name);
    if (known == m_effects.end() || known->second.changed)
    {
        Load(asked);
    }
    const Effect &effect = m_effects[asked.name];
    return effect.shader ? &effect : nullptr;
}

void ScreenEffects::Load(const SceneEffect &asked)
{
    Effect &effect = m_effects[asked.name];
    effect.changed = false;
    const ResourceFolders resources = m_resources.IsEmpty() ? Game::GetInstance().conf.GetResources() : m_resources;
    for (const SceneEffect::Problem &problem : asked.FindProblems(resources))
    {
        if (problem.setting.empty())
        {
            Fail(asked.name, problem.message);
            return;
        }
        LOG_WARNING("[ScreenEffects] {}", problem.message); // The rest of the effect still works.
    }
    try
    {
        const std::string file = SceneEffect::FileFor(resources, asked.name);
        auto settings = ShaderSetting::ReadFile(file);
        effect.shader = std::make_unique<Shader>(file);
        effect.settings = std::move(settings);
        m_errors.erase(asked.name);
    }
    catch (const std::exception &error)
    {
        Fail(asked.name, asked.name + ".shader: " + error.what());
    }
}

void ScreenEffects::Fail(const std::string &name, const std::string &reason)
{
    if (m_effects[name].shader)
    {
        LOG_DEBUG("[ScreenEffects] Still drawing the last version of {} that worked: {}", name, reason);
    }
    else
    {
        LOG_ERROR("[ScreenEffects] Drawing without {}: {}", name, reason);
    }
    m_errors[name] = reason;
}

bool ScreenEffects::Resize(int width, int height)
{
    if (width == m_width && height == m_height)
    {
        return true;
    }
    ReleasePictures();
    glGenTextures(2, m_pictures);
    glGenFramebuffers(2, m_framebuffers);
    for (int i = 0; i < 2; ++i)
    {
        glBindTexture(GL_TEXTURE_2D, m_pictures[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffers[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_pictures[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            LOG_ERROR("[ScreenEffects] Drawing without effects: no {}x{} picture for them", width, height);
            ReleasePictures();
            return false;
        }
    }
    m_width = width;
    m_height = height;
    return true;
}

void ScreenEffects::ReleasePictures()
{
    glDeleteFramebuffers(2, m_framebuffers);
    glDeleteTextures(2, m_pictures);
    m_framebuffers[0] = m_framebuffers[1] = m_pictures[0] = m_pictures[1] = 0;
    m_width = m_height = 0;
}

void ScreenEffects::Reload(const std::string &name)
{
    if (const auto known = m_effects.find(name); known != m_effects.end())
    {
        known->second.changed = true;
    }
}

void ScreenEffects::Reload()
{
    m_effects.clear();
    m_errors.clear();
    m_glow.Shutdown();
}

void ScreenEffects::Shutdown()
{
    Reload();
    ReleasePictures();
    glDeleteVertexArrays(1, &m_emptyVao);
    glDeleteSamplers(1, &m_smooth);
    m_emptyVao = m_smooth = 0;
}
