/**
 * @file ScreenEffects.h
 * @brief Draws a scene's list of effects on its finished picture
 */

#pragma once

#include "systems/Glow.h"
#include "systems/SceneEffect.h"

#include <glad/glad.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

class Shader;
struct ShaderSetting;

/**
 * @brief Runs a picture through effects, one after the other
 *
 * An effect is one file in shaders/effects: a full-screen shader that reads the picture so far and returns its
 * own. It gets `uniform sampler2D picture`, read smoothly between pixels, `uniform float time` in seconds if it has
 * one, and its settings (ShaderSetting). So a new effect needs no C++. Bloom is the exception: Glow draws its blurs.
 *
 * An effect that can't be drawn is left out and its reason kept in GetErrors(), so a mistake never stops the frame.
 *
 * @note Main thread with a current OpenGL context only. Call Shutdown() before the context goes away.
 */
class ScreenEffects
{
public:
    /// @param resources Where shaders/effects is; empty for what the running game or the open scene uses
    explicit ScreenEffects(const ResourceFolders &resources = {});
    ~ScreenEffects();

    /**
     * @brief Draw @p picture with its effects into the rectangle @p x, @p y, @p width, @p height of the bound framebuffer
     * @param picture Texture of exactly @p width by @p height
     * @param seconds Time for effects that move
     * @return false if no effect changes the picture; nothing is drawn then
     * @note Leaves OpenGL state as it was
     */
    bool Draw(GLuint picture, int x, int y, int width, int height, const std::vector<SceneEffect> &effects, float seconds);

    /// Whether any of them is meant to change the picture
    static bool AnyOn(const std::vector<SceneEffect> &effects);

    /// Why effects can't be drawn as their files are now, by effect name. Found, and logged, when they would be drawn.
    const std::map<std::string, std::string> &GetErrors() const { return m_errors; }

    /// Forget every shader, so the next Draw() reads the files again
    void Reload();

    /// The file of one effect changed. The next Draw() reads it, and stays with the last version that works if this one doesn't.
    void Reload(const std::string &name);

    void Shutdown();

private:
    struct Effect
    {
        std::unique_ptr<Shader> shader; ///< None if it could not be loaded
        std::vector<ShaderSetting> settings;
        bool changed = false; ///< Read the file again before drawing
    };

    const Effect *Find(const SceneEffect &effect);
    void Load(const SceneEffect &effect);
    void Fail(const std::string &name, const std::string &reason);
    bool Resize(int width, int height);
    void ReleasePictures();

    ResourceFolders m_resources;
    std::map<std::string, Effect> m_effects; ///< By name
    std::map<std::string, std::string> m_errors;
    Glow m_glow;
    GLuint m_emptyVao = 0;
    GLuint m_smooth = 0; ///< Sampler that reads between pixels

    // Where all but the last effect draw, in turns. Kept between frames until the size changes.
    GLuint m_framebuffers[2] = {};
    GLuint m_pictures[2] = {};
    int m_width = 0;
    int m_height = 0;
};
