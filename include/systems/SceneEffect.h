/**
 * @file SceneEffect.h
 * @brief One entry of a scene's `effects` list. No OpenGL, so tools can read scenes with it.
 */

#pragma once

#include "util/ResourceFolders.h"

#include <map>
#include <string>
#include <vector>

namespace YAML
{
    class Node;
}

/**
 * @brief An effect on the finished picture of a scene, and the settings the scene gives it
 *
 * @code{.yaml}
 * effects:              # in this order; each one changes the picture that the one before it left
 *   - effect: Bloom     # shaders/effects/Bloom.shader
 *     strength: 1.5     # settings the scene changes; the others keep the shader's own values
 *   - effect: Lens
 *     enabled: false    # in the list, but not drawn
 * @endcode
 *
 * @see ScreenEffects for the drawing, ShaderSetting for how a shader lists its settings
 */
struct SceneEffect
{
    std::string name; ///< File in shaders/effects, without ".shader"
    bool enabled = true;
    std::map<std::string, float> settings; ///< By key; a color has one for each of `.r`, `.g` and `.b`

    /// The one effect that needs more than its own file: Glow draws the blurs its shader adds to the picture.
    static constexpr const char *Bloom = "Bloom";

    static std::string FileFor(const ResourceFolders &resources, const std::string &name);

    /**
     * @brief Read a scene's effects, in drawing order
     *
     * `environment.glow`, the way to ask for bloom before there was a list, counts as a Bloom at the start of it.
     * @throws YAML::Exception, with the line, for an entry or a value that can't be used. Whether the shader exists
     *         and has these settings is up to FindProblems().
     */
    static std::vector<SceneEffect> ListFromScene(const YAML::Node &scene);

    struct Problem
    {
        std::string setting; ///< Empty if the whole effect can't be drawn
        std::string message;
    };

    /// What keeps this effect from looking as the scene asks: its file, or settings the file doesn't have
    std::vector<Problem> FindProblems(const ResourceFolders &resources) const;
};

/**
 * @brief A ready-made list of effects: a file in shaders/effects/presets with a name, a hint and `effects` as in a scene
 *
 * Using one copies its effects into the scene. After that they are the scene's own.
 */
struct EffectPreset
{
    std::string id;    ///< The file, without ".yaml"
    std::string label; ///< Its `name`
    std::string hint;  ///< Or what is wrong with the file

    static std::string FileFor(const ResourceFolders &resources, const std::string &id);

    /// Every preset, sorted by id
    static std::vector<EffectPreset> List(const ResourceFolders &resources);
};
