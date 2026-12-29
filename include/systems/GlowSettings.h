/**
 * @file GlowSettings.h
 * @brief How bright parts of a scene bleed light. No OpenGL, so tools can read scenes with it.
 */

#pragma once

/**
 * @brief The settings of a Bloom in a scene's effects
 * @see effects/Bloom.shader for the settings in a scene file, Glow for the drawing
 */
struct GlowSettings
{
    float strength = 0.0f;  ///< How much light is added; 0 is no glow and draws nothing extra
    float threshold = 0.9f; ///< Brightness (strongest of r, g, b on screen) where glowing starts, 0 to 1
    float size = 0.1f;      ///< How far the light reaches, as a share of the picture's height, 0 to 1

    bool IsOn() const { return strength > 0.0f; }
};
