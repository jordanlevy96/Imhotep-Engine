/**
 * @file StressRender.h
 * @brief Optional rendering for the stress benchmark: a GL context, lit cubes and a camera
 *
 * Kept apart from StressScene so the default benchmark stays headless. With rendering on,
 * every stress entity gets the same components a lit scene object gets from a scene file
 * (RenderComponent with Lighting.shader and cube.obj, plus Lighting pointing at one light),
 * so RenderSystem::Update walks the same code path the game and editor use.
 */

#pragma once

#include "Camera.h"
#include "controllers/Registry.h"

#include <cstdint>
#include <string>
#include <vector>

namespace imhotep::perf
{
    /**
     * @brief Rendering settings for the stress benchmark
     */
    struct StressRenderConfig
    {
        bool enabled = false; ///< Draw the scene each tick and time it
        bool shadows = false; ///< Add a sun and draw its shadows
        bool sprites = false; ///< Pictures in place of lit cubes
        int width = 1280;     ///< Window width in screen coordinates
        int height = 720;     ///< Window height in screen coordinates
    };

    /**
     * @brief What the GL context is and what was drawn
     */
    struct StressRenderInfo
    {
        std::string glRenderer;          ///< GL_RENDERER, e.g. "llvmpipe" or "Apple M2"
        std::string glVersion;           ///< GL_VERSION
        int framebufferWidth = 0;        ///< Drawable size in pixels (Retina is 2x the window)
        int framebufferHeight = 0;       ///< Drawable size in pixels
        size_t drawnEntities = 0;        ///< Entities with a RenderComponent or a Sprite
        size_t lightEntities = 0;        ///< Light entities added for the lit shader
        double coveredPixelFraction = 0; ///< Share of the last frame not left at the clear color
    };

    /**
     * @brief Open a window with a current GL context through WindowManager, vsync off
     * @param config Window size
     * @param info Receives renderer, version and framebuffer size
     * @param error Set on failure (for example, no display)
     * @return false if the window or GL loading failed
     */
    bool OpenStressRenderContext(const StressRenderConfig &config, StressRenderInfo &info, std::string &error);

    /**
     * @brief Free cached meshes and shaders, then close the window
     * @note Call Registry::Shutdown() first, so no RenderComponent outlives the context.
     */
    void CloseStressRenderContext();

    /**
     * @brief Give every existing entity a lit cube and add one light
     * @param registry Registry holding the stress scene
     * @param resourceRoot Folder holding shaders/ and models/, ending in '/'
     * @param info Receives drawn and light entity counts
     * @param error Set if the shader or mesh failed to load
     * @return false if the shader or mesh failed to load
     * @note Needs a current GL context.
     */
    bool AttachStressRenderComponents(Registry &registry, const std::string &resourceRoot,
                                      StressRenderInfo &info, std::string &error);

    /**
     * @brief Give every existing entity a picture that plays its frames, from four different files in turn
     *
     * Each stands at another distance, so that sorting them is part of what is timed.
     * @note Needs a current GL context, and the placeholder pictures that the build draws.
     */
    bool AttachStressSprites(Registry &registry, const std::string &resourceRoot, StressRenderInfo &info, std::string &error);

    /**
     * @brief Camera that frames the whole stress scene (roots spread over -100..100 in x and y)
     */
    Camera MakeStressCamera(int framebufferWidth, int framebufferHeight);

    /** @brief Background color the benchmark clears to; used to count covered pixels. */
    constexpr float kStressClearColor[3] = {0.0f, 0.0f, 0.0f};

    /**
     * @brief Share of pixels that differ from the clear color
     * @param rgb Top-to-bottom 8-bit RGB pixels from FrameCapture::ReadBackBuffer
     */
    double CoveredPixelFraction(const std::vector<std::uint8_t> &rgb);
}
