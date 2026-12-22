/**
 * @file FrameCapture.h
 * @brief Read the current OpenGL back buffer and save it, for render tests and screenshots
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace FrameCapture
{
    /**
     * @brief Read the back buffer of the current context before it is swapped
     * @param width Framebuffer width in pixels
     * @param height Framebuffer height in pixels
     * @param rgb Receives 8-bit RGB pixels, rows top to bottom
     * @return false with @p error set if the size is invalid or glReadPixels fails
     * @note Restores GL_READ_BUFFER and GL_PACK_ALIGNMENT.
     */
    bool ReadBackBuffer(int width, int height, std::vector<std::uint8_t> &rgb, std::string &error);

    /** @brief Write top-to-bottom RGB pixels as a binary PPM (P6), replacing any existing file. */
    bool WritePPM(const std::string &path, int width, int height, const std::vector<std::uint8_t> &rgb,
                  std::string &error);
}
