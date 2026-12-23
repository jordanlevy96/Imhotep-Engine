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

    /**
     * @brief Copy a rectangle out of top-to-bottom RGB pixels
     * @param x,y Top-left corner of the rectangle, in pixels from the image's top-left
     * @return false with @p error set if the rectangle is empty or falls outside the image
     */
    bool CropRGB(int width, int height, const std::vector<std::uint8_t> &rgb, int x, int y, int cropWidth,
                 int cropHeight, std::vector<std::uint8_t> &cropped, std::string &error);

    /** @brief Encode top-to-bottom RGB pixels as PNG bytes in memory. */
    bool EncodePNG(int width, int height, const std::vector<std::uint8_t> &rgb, std::string &png,
                   std::string &error);

    /** @brief Write top-to-bottom RGB pixels as a PNG file, replacing any existing file. */
    bool WritePNG(const std::string &path, int width, int height, const std::vector<std::uint8_t> &rgb,
                  std::string &error);
}
