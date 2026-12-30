/**
 * @file PlaceholderPictures.cpp
 * @brief Draws the plain shapes that the pictures demo and its tests show
 *
 * The build runs it and git ignores what it writes, so the repository holds no made-up artwork. Put your own pictures
 * in a scene in their place.
 *
 * Usage: imhotep-placeholder-pictures <folder>
 */

#include <glm/glm.hpp>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    using Shape = std::function<float(glm::vec2)>; ///< Pixels to its edge, below 0 inside

    const glm::vec3 kEdge(26, 28, 44);
    constexpr float kEdgeWidth = 2.5f;

    /// A sheet of equal frames. Places in a frame count from its bottom middle, y up, as a figure stands.
    class Sheet
    {
    public:
        Sheet(int width, int height, int columns = 1, int rows = 1)
            : m_frame(width, height), m_columns(columns), m_size(width * columns, height * rows), m_pixels(m_size.x * m_size.y, glm::vec4(0.0f))
        {
        }

        void Fill(int frame, const glm::vec3 &color, const Shape &shape)
        {
            for (int y = 0; y < m_frame.y; ++y)
            {
                for (int x = 0; x < m_frame.x; ++x)
                {
                    const float inside = glm::clamp(0.5f - shape({x + 0.5f - m_frame.x * 0.5f, m_frame.y - y - 0.5f}), 0.0f, 1.0f);
                    glm::vec4 &pixel = m_pixels[(frame / m_columns * m_frame.y + y) * m_size.x + frame % m_columns * m_frame.x + x];
                    const float covered = inside + pixel.a * (1.0f - inside);
                    if (covered > 0.0f)
                    {
                        pixel = {(color * inside + glm::vec3(pixel) * pixel.a * (1.0f - inside)) / covered, covered};
                    }
                }
            }
        }

        /// With a dark edge
        void Draw(int frame, const glm::vec3 &color, const Shape &shape)
        {
            Fill(frame, kEdge, shape);
            Fill(frame, color, [&](glm::vec2 at) { return shape(at) + kEdgeWidth; });
        }

        bool Save(const std::filesystem::path &path) const
        {
            std::vector<unsigned char> bytes;
            for (const glm::vec4 &pixel : m_pixels)
            {
                for (const float value : {pixel.r, pixel.g, pixel.b, pixel.a * 255.0f})
                {
                    bytes.push_back(static_cast<unsigned char>(std::lround(value)));
                }
            }
            return stbi_write_png(path.string().c_str(), m_size.x, m_size.y, 4, bytes.data(), m_size.x * 4) != 0;
        }

    private:
        glm::ivec2 m_frame;
        int m_columns;
        glm::ivec2 m_size;
        std::vector<glm::vec4> m_pixels;
    };

    Shape Box(glm::vec2 from, glm::vec2 to)
    {
        return [=](glm::vec2 at)
        {
            const glm::vec2 out = glm::abs(at - (from + to) * 0.5f) - (to - from) * 0.5f;
            return glm::length(glm::max(out, 0.0f)) + std::min(std::max(out.x, out.y), 0.0f);
        };
    }

    Shape Disc(glm::vec2 middle, float radius)
    {
        return [=](glm::vec2 at) { return glm::distance(at, middle) - radius; };
    }

    /// A line with round ends
    Shape Line(glm::vec2 from, glm::vec2 to, float width)
    {
        return [=](glm::vec2 at)
        {
            const float share = glm::clamp(glm::dot(at - from, to - from) / glm::dot(to - from, to - from), 0.0f, 1.0f);
            return glm::distance(at, glm::mix(from, to, share)) - width * 0.5f;
        };
    }

    /// Something tall, seen from the front and above
    Sheet Tower()
    {
        Sheet sheet(112, 208);
        sheet.Draw(0, {116, 124, 150}, Box({-54, 1}, {54, 130}));
        sheet.Draw(0, {168, 176, 200}, Box({-54, 100}, {54, 180}));
        sheet.Draw(0, {204, 210, 228}, Box({-34, 126}, {34, 206}));
        sheet.Draw(0, {70, 76, 104}, Box({-16, 1}, {16, 52}));
        return sheet;
    }

    Sheet Crate()
    {
        Sheet sheet(36, 40);
        sheet.Draw(0, {186, 132, 78}, Box({-17, 1}, {17, 24}));
        sheet.Draw(0, {222, 172, 112}, Box({-17, 20}, {17, 39}));
        return sheet;
    }

    /// One tile that runs to the right in 8 frames. Its ends meet the next tile's.
    Sheet Belt()
    {
        Sheet sheet(64, 64, 8);
        for (int frame = 0; frame < 8; ++frame)
        {
            sheet.Fill(frame, kEdge, Box({-40, 2}, {40, 62}));
            sheet.Fill(frame, {84, 90, 112}, Box({-40, 6}, {40, 58}));
            for (int i = -2; i <= 2; ++i)
            {
                const float x = i * 32.0f + frame * 8.0f;
                sheet.Fill(frame, {214, 190, 92}, Line({x - 7, 20}, {x + 5, 32}, 5));
                sheet.Fill(frame, {214, 190, 92}, Line({x - 7, 44}, {x + 5, 32}, 5));
            }
        }
        return sheet;
    }

    /// Walking in 4 frames: toward the camera, away from it, and to the right
    Sheet Figure()
    {
        Sheet sheet(48, 72, 4, 3);
        for (int frame = 0; frame < 12; ++frame)
        {
            const float step = std::array<float, 4>{0, 1, 0, -1}[frame % 4];
            const bool side = frame / 4 == 2;
            const float bob = step == 0.0f ? 2.0f : 0.0f;
            for (const float leg : {-1.0f, 1.0f})
            {
                const glm::vec2 foot = side ? glm::vec2(leg * step * 9.0f, 5.0f) : glm::vec2(leg * 7.0f, 5.0f + std::max(leg * step, 0.0f) * 5.0f);
                sheet.Draw(frame, {70, 84, 150}, Line({side ? 0.0f : leg * 6.0f, 24}, foot, 10));
            }
            sheet.Draw(frame, {232, 116, 74}, Line({0, 26 + bob}, {0, 36 + bob}, 27));
            sheet.Draw(frame, {244, 208, 170}, Disc({0, 56 + bob}, 13));
            if (frame / 4 != 1) // The face
            {
                for (const float eye : {-5.0f, 5.0f})
                {
                    sheet.Fill(frame, kEdge, Disc({side ? 6.0f + eye * 0.5f : eye, 56 + bob}, 2));
                }
            }
        }
        return sheet;
    }

    /// A ground of 12 x 9 tiles
    Sheet Floor()
    {
        Sheet sheet(768, 576);
        sheet.Fill(0, {118, 158, 122}, Box({-384, 0}, {384, 576}));
        for (int y = 0; y < 9; ++y)
        {
            for (int x = y % 2; x < 12; x += 2)
            {
                const glm::vec2 from(x * 64.0f - 384.0f, y * 64.0f);
                sheet.Fill(0, {108, 148, 114}, Box(from, from + 64.0f));
            }
        }
        return sheet;
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        std::cerr << "Usage: imhotep-placeholder-pictures <folder>\n";
        return 2;
    }
    const std::filesystem::path folder(argv[1]);
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const bool saved = Tower().Save(folder / "tower.png") && Crate().Save(folder / "crate.png") && Belt().Save(folder / "belt.png") &&
                       Figure().Save(folder / "figure.png") && Floor().Save(folder / "floor.png");
    if (!saved)
    {
        std::cerr << "Can't write to " << folder << '\n';
    }
    return saved ? 0 : 1;
}
