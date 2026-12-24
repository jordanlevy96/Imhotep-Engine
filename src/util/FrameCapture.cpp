/**
 * @file FrameCapture.cpp
 * @brief Back-buffer readback and PPM output
 */

#include "util/FrameCapture.h"

#include <glad/glad.h>

// Static so this copy cannot clash with other translation units that also implement stb_image_write.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <limits>

namespace FrameCapture
{
    namespace
    {
        bool MatchesSize(int width, int height, const std::vector<std::uint8_t> &rgb, std::string &error)
        {
            if (width <= 0 || height <= 0 ||
                rgb.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3)
            {
                error = "pixel buffer does not match " + std::to_string(width) + "x" + std::to_string(height);
                return false;
            }
            return true;
        }
    }

    bool ReadBackBuffer(int width, int height, std::vector<std::uint8_t> &rgb, std::string &error)
    {
        if (width <= 0 || height <= 0 ||
            static_cast<std::size_t>(width) > std::numeric_limits<std::size_t>::max() / static_cast<std::size_t>(height) / 3)
        {
            error = "framebuffer dimensions are invalid";
            return false;
        }
        const std::size_t rowBytes = static_cast<std::size_t>(width) * 3;
        std::vector<std::uint8_t> bottomUp(rowBytes * static_cast<std::size_t>(height));

        GLint previousReadBuffer = GL_BACK;
        GLint previousPackAlignment = 4;
        glGetIntegerv(GL_READ_BUFFER, &previousReadBuffer);
        glGetIntegerv(GL_PACK_ALIGNMENT, &previousPackAlignment);
        while (glGetError() != GL_NO_ERROR)
        {
        }
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, bottomUp.data());
        const GLenum readError = glGetError();
        glPixelStorei(GL_PACK_ALIGNMENT, previousPackAlignment);
        glReadBuffer(static_cast<GLenum>(previousReadBuffer));
        if (readError != GL_NO_ERROR)
        {
            error = "glReadPixels failed with error " + std::to_string(readError);
            return false;
        }

        rgb.resize(bottomUp.size());
        for (int row = 0; row < height; ++row)
        {
            const std::size_t source = static_cast<std::size_t>(height - 1 - row) * rowBytes;
            std::copy_n(bottomUp.begin() + static_cast<std::ptrdiff_t>(source), rowBytes,
                        rgb.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(row) * rowBytes));
        }
        return true;
    }

    bool WritePPM(const std::string &path, int width, int height, const std::vector<std::uint8_t> &rgb,
                  std::string &error)
    {
        if (!MatchesSize(width, height, rgb, error))
        {
            return false;
        }
        std::FILE *output = std::fopen(path.c_str(), "wb");
        if (!output)
        {
            error = "cannot create " + path;
            return false;
        }
        const std::string header = "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
        bool written = std::fwrite(header.data(), 1, header.size(), output) == header.size() &&
                       std::fwrite(rgb.data(), 1, rgb.size(), output) == rgb.size();
        if (std::fclose(output) != 0)
        {
            written = false;
        }
        if (!written)
        {
            error = "failed while writing " + path;
            std::remove(path.c_str());
            return false;
        }
        return true;
    }

    bool CropRGB(int width, int height, const std::vector<std::uint8_t> &rgb, int x, int y, int cropWidth,
                 int cropHeight, std::vector<std::uint8_t> &cropped, std::string &error)
    {
        if (!MatchesSize(width, height, rgb, error))
        {
            return false;
        }
        if (x < 0 || y < 0 || cropWidth <= 0 || cropHeight <= 0 || cropWidth > width - x || cropHeight > height - y)
        {
            error = "crop rectangle is outside the " + std::to_string(width) + "x" + std::to_string(height) + " image";
            return false;
        }
        const std::size_t sourceRow = static_cast<std::size_t>(width) * 3;
        const std::size_t targetRow = static_cast<std::size_t>(cropWidth) * 3;
        cropped.resize(targetRow * static_cast<std::size_t>(cropHeight));
        for (int row = 0; row < cropHeight; ++row)
        {
            const std::size_t source = static_cast<std::size_t>(y + row) * sourceRow + static_cast<std::size_t>(x) * 3;
            std::copy_n(rgb.begin() + static_cast<std::ptrdiff_t>(source), targetRow,
                        cropped.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(row) * targetRow));
        }
        return true;
    }

    bool EncodePNG(int width, int height, const std::vector<std::uint8_t> &rgb, std::string &png, std::string &error)
    {
        if (!MatchesSize(width, height, rgb, error))
        {
            return false;
        }
        png.clear();
        const auto append = [](void *context, void *data, int size)
        {
            static_cast<std::string *>(context)->append(static_cast<const char *>(data), static_cast<std::size_t>(size));
        };
        if (!stbi_write_png_to_func(append, &png, width, height, 3, rgb.data(), width * 3) || png.empty())
        {
            error = "PNG encoding failed";
            return false;
        }
        return true;
    }

    bool WritePNG(const std::string &path, int width, int height, const std::vector<std::uint8_t> &rgb,
                  std::string &error)
    {
        std::string png;
        if (!EncodePNG(width, height, rgb, png, error))
        {
            return false;
        }
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(png.data(), static_cast<std::streamsize>(png.size()));
        output.close();
        if (!output)
        {
            error = "failed while writing " + path;
            std::remove(path.c_str());
            return false;
        }
        return true;
    }
}
