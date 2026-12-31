/**
 * @file HTMLRendererMT.cpp
 * @brief Multi-threaded HTML/CSS renderer using litehtml + FreeType
 *
 * CRITICAL: This system uses TWO threads:
 * - **Main thread**: OpenGL operations, texture uploads, input handling
 * - **Render thread**: litehtml rendering, FreeType text rasterization
 *
 * Thread Safety:
 * - m_mutex protects: m_html, m_pendingHTML, m_renderRequested
 * - m_bufferMutex protects: m_backBuffer ↔ m_frontBuffer swap
 * - NEVER call OpenGL from render thread
 * - NEVER call FreeType from main thread
 *
 * Performance: Render thread runs async (~5-15ms), main thread only pays texture upload (~1-2ms)
 */

#include <glad/glad.h>
#include "systems/HTMLRendererMT.h"
#include "systems/ReactiveUI.h"
#include "controllers/Game.h"
#include "controllers/WindowManager.h"
#include "util/Logger.h"

#include <array>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <unordered_set>
#include <cctype>
#include <cmath>
#include FT_SYNTHESIS_H

// stb_image for decoding PNGs from data URIs (implementation in Mesh.cpp)
#include "stb_image.h"

#include <yaml-cpp/binary.h> // For base64 decoding

namespace
{
    /// Blend one 8-bit channel: src over dst with coverage a (0-255), integer math.
    inline uint8_t BlendChannel(uint8_t src, uint8_t dst, uint32_t a)
    {
        return static_cast<uint8_t>((src * a + dst * (255u - a) + 127u) / 255u);
    }

    inline void BlendPixel(uint8_t *pixel, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
    {
        if (a == 255)
        {
            pixel[0] = r;
            pixel[1] = g;
            pixel[2] = b;
            pixel[3] = 255;
            return;
        }
        pixel[0] = BlendChannel(r, pixel[0], a);
        pixel[1] = BlendChannel(g, pixel[1], a);
        pixel[2] = BlendChannel(b, pixel[2], a);
        pixel[3] = std::max(pixel[3], a);
    }

    /// Proportional (UI) font files to try, in order (first one that exists wins).
    const char *const kSansFontCandidates[] = {
        "/System/Library/Fonts/SFNS.ttf",                             // macOS (San Francisco)
        "/System/Library/Fonts/Helvetica.ttc",                        // macOS
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",            // Debian/Ubuntu
        "/usr/share/fonts/TTF/DejaVuSans.ttf",                        // Arch
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",          // Fedora
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "C:/Windows/Fonts/segoeui.ttf",                               // Windows
        "C:/Windows/Fonts/arial.ttf",
    };

    /// Monospace font files to try, in order (first one that exists wins).
    const char *const kFontCandidates[] = {
        "/System/Library/Fonts/Menlo.ttc",                            // macOS
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",        // Debian/Ubuntu
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",                    // Arch
        "/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf", // Fedora
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
        "C:/Windows/Fonts/consola.ttf",                               // Windows
        "C:/Windows/Fonts/cour.ttf",
    };
}

// Software rendering document container for litehtml
class HTMLRendererMT::SoftwareRenderer : public litehtml::document_container
{
public:
    struct Glyph
    {
        bool present = false;
        int width = 0, height = 0;
        int bearingX = 0, bearingY = 0;
        int advance = 0;             // Advance in whole pixels
        std::vector<uint8_t> bitmap; // Grayscale bitmap
    };

    static constexpr int kFirstGlyph = 32;
    static constexpr int kGlyphCount = 127 - kFirstGlyph; // printable ASCII

    struct FontInfo
    {
        std::string name;
        int size = 0;
        int weight = 0;
        int ascent = 0;
        int descent = 0;
        bool hasGlyphs = false;
        std::array<Glyph, kGlyphCount> glyphs; // indexed by (char - kFirstGlyph)

        const Glyph *Find(char c) const
        {
            const int index = static_cast<unsigned char>(c) - kFirstGlyph;
            if (index < 0 || index >= kGlyphCount || !glyphs[index].present)
                return nullptr;
            return &glyphs[index];
        }
    };

    using FontPtr = std::shared_ptr<const FontInfo>;

    struct ImageData
    {
        int width = 0;
        int height = 0;
        std::vector<uint8_t> pixels; // RGBA pixels
    };

    SoftwareRenderer(FrameBuffer *buffer)
        : m_buffer(buffer)
    {
        // Only this (render) thread decodes data-URI images; set the flip flag
        // thread-locally instead of toggling stb_image's process-wide flag,
        // which races with texture loads on the main thread.
        stbi_set_flip_vertically_on_load_thread(0);

        if (FT_Init_FreeType(&m_ft_library))
        {
            LOG_ERROR("[SoftwareRenderer] Failed to initialize FreeType");
            m_ft_library = nullptr;
        }
        else
        {
            LOG_INFO("[SoftwareRenderer] FreeType initialized");
        }
    }

    ~SoftwareRenderer()
    {
        // Destroy the document first: its destructor calls delete_font().
        m_document.reset();
        for (FaceSlot &slot : m_faces)
        {
            if (slot.face)
            {
                FT_Done_Face(slot.face);
            }
        }
        if (m_ft_library)
        {
            FT_Done_FreeType(m_ft_library);
        }
    }

    void RenderHTML(const std::string &html, const Inspector *inspector)
    {
        m_usedImages.clear();
        try
        {
            LOG_TRACE_L2("[SoftwareRenderer] Creating document from HTML ({} bytes)", html.size());

            m_document = litehtml::document::createFromString(html.c_str(), this);
            if (m_document)
            {
                m_document->render(CssWidth());
                if (inspector && *inspector)
                {
                    (*inspector)(m_document);
                }
                RenderToBuffer();
            }
            else
            {
                LOG_ERROR("[SoftwareRenderer] Failed to create document");
                ClearBuffer();
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("[SoftwareRenderer] Exception: {}", e.what());
        }

        EvictUnusedImages();
    }

    void ClearBuffer()
    {
        if (!m_buffer->pixels.empty())
        {
            std::memset(m_buffer->pixels.data(), 0, m_buffer->pixels.size());
        }
    }

    void RenderToBuffer()
    {
        ClearBuffer();
        if (m_buffer->width == 0 || m_buffer->height == 0)
        {
            return;
        }

        m_clips.assign(1, {0, 0, static_cast<int>(m_buffer->width), static_cast<int>(m_buffer->height)});
        litehtml::position clip(0, 0, CssWidth(), CssHeight());
        m_document->draw((litehtml::uint_ptr)0, 0, 0, &clip);
    }

    // Minimal litehtml::document_container implementation
    litehtml::uint_ptr create_font(const litehtml::font_description &descr,
                                   const litehtml::document *doc,
                                   litehtml::font_metrics *fm) override
    {
        // Glyphs are rasterized at the buffer's resolution; litehtml gets their metrics in CSS pixels.
        const float ratio = m_buffer->pixelRatio;
        const int size = std::max(1, static_cast<int>(descr.size * ratio));
        FontPtr font = GetOrLoadFont(descr.family, size, descr.weight);

        litehtml::uint_ptr font_id = m_next_font_id++;
        m_fonts[font_id] = font;

        if (fm)
        {
            fm->height = size / ratio;
            fm->ascent = font->ascent / ratio;
            fm->descent = font->descent / ratio;
            fm->x_height = (size / 2) / ratio;
            fm->draw_spaces = true;
        }
        return font_id;
    }

    void delete_font(litehtml::uint_ptr hFont) override
    {
        m_fonts.erase(hFont);
    }

    litehtml::pixel_t text_width(const char *text, litehtml::uint_ptr hFont) override
    {
        const FontInfo *font = FindFont(hFont);
        if (!font || !text)
            return 0;

        int width = 0;
        for (const char *c = text; *c; c++)
        {
            if (const Glyph *glyph = font->Find(*c))
            {
                width += glyph->advance;
            }
        }
        return static_cast<litehtml::pixel_t>(width) / m_buffer->pixelRatio;
    }

    void draw_text(litehtml::uint_ptr hdc, const char *text, litehtml::uint_ptr hFont,
                   litehtml::web_color color, const litehtml::position &pos) override
    {
        if (!text || !*text)
            return;

        const FontInfo *font = FindFont(hFont);
        if (!font)
            return;

        // pos.y is the top of the text box; baseline = top + ascent.
        const int baseline = static_cast<int>(pos.y * m_buffer->pixelRatio) + font->ascent;
        int x = static_cast<int>(pos.x * m_buffer->pixelRatio);

        for (const char *c = text; *c; c++)
        {
            const Glyph *glyph = font->Find(*c);
            if (!glyph)
                continue;

            DrawGlyph(*glyph, x + glyph->bearingX, baseline - glyph->bearingY, color);
            x += glyph->advance;
        }
    }

    void DrawGlyph(const Glyph &glyph, int x, int y, litehtml::web_color color)
    {
        if (glyph.bitmap.empty())
            return;

        // Clip the glyph rectangle once instead of bounds-checking every pixel.
        const int bufW = static_cast<int>(m_buffer->width);
        const ClipRect &clip = m_clips.back();
        const int x0 = std::max(0, clip.left - x);
        const int y0 = std::max(0, clip.top - y);
        const int x1 = std::min(glyph.width, clip.right - x);
        const int y1 = std::min(glyph.height, clip.bottom - y);
        if (x0 >= x1 || y0 >= y1)
            return;

        for (int py = y0; py < y1; py++)
        {
            const uint8_t *src = &glyph.bitmap[static_cast<size_t>(py) * glyph.width];
            uint8_t *row = &m_buffer->pixels[(static_cast<size_t>(y + py) * bufW + x) * 4];
            for (int px = x0; px < x1; px++)
            {
                const uint8_t coverage = src[px];
                if (coverage == 0)
                    continue;
                // Combine glyph coverage with the text color's own alpha.
                const uint8_t alpha = static_cast<uint8_t>((coverage * static_cast<uint32_t>(color.alpha) + 127u) / 255u);
                if (alpha == 0)
                    continue;
                BlendPixel(row + px * 4, color.red, color.green, color.blue, alpha);
            }
        }
    }

    litehtml::pixel_t pt_to_px(float pt) const override
    {
        return (pt * 96.0f) / 72.0f;
    }

    litehtml::pixel_t get_default_font_size() const override
    {
        return 16;
    }

    const char *get_default_font_name() const override
    {
        return "Arial";
    }

    void draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker &marker) override {}

    void load_image(const char *src, const char *baseurl, bool redraw_on_ready) override
    {
        if (!src)
            return;

        std::string url(src);
        m_usedImages.insert(url);

        if (m_imageCache.find(url) != m_imageCache.end())
        {
            return;
        }

        static const std::string kPngPrefix = "data:image/png;base64,";
        if (url.compare(0, kPngPrefix.size(), kPngPrefix) != 0)
        {
            return;
        }

        std::vector<unsigned char> pngData = YAML::DecodeBase64(url.substr(kPngPrefix.size()));
        if (pngData.empty())
        {
            LOG_ERROR("[SoftwareRenderer] Failed to decode base64 data URI");
            m_imageCache[url] = ImageData{}; // remember the failure; don't retry every frame
            return;
        }

        // PNGs are top-down already; the flip flag is cleared for this thread in the constructor.
        int width = 0, height = 0, channels = 0;
        unsigned char *pixels = stbi_load_from_memory(pngData.data(), static_cast<int>(pngData.size()),
                                                      &width, &height, &channels, 4 /* RGBA */);
        if (!pixels)
        {
            LOG_ERROR("[SoftwareRenderer] Failed to decode PNG from data URI");
            m_imageCache[url] = ImageData{};
            return;
        }

        ImageData &imgData = m_imageCache[url];
        imgData.width = width;
        imgData.height = height;
        imgData.pixels.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
        stbi_image_free(pixels);

        LOG_TRACE_L2("[SoftwareRenderer] Loaded image from data URI: {}x{}", width, height);
    }

    void get_image_size(const char *src, const char *baseurl, litehtml::size &sz) override
    {
        sz.width = 0;
        sz.height = 0;
        if (!src)
            return;

        std::string url(src);
        m_usedImages.insert(url);
        auto it = m_imageCache.find(url);
        if (it != m_imageCache.end())
        {
            sz.width = it->second.width;
            sz.height = it->second.height;
        }
    }

    void draw_image(litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
                    const std::string &url, const std::string &base_url) override
    {
        m_usedImages.insert(url);
        auto it = m_imageCache.find(url);
        if (it == m_imageCache.end())
            return;

        const ImageData &img = it->second;
        const litehtml::position box = ToBuffer(layer.border_box);
        const int dst_x = static_cast<int>(box.x);
        const int dst_y = static_cast<int>(box.y);
        const int dst_w = static_cast<int>(box.width);
        const int dst_h = static_cast<int>(box.height);
        if (img.pixels.empty() || img.width <= 0 || img.height <= 0 || dst_w <= 0 || dst_h <= 0)
            return;

        // Visible destination range only.
        const int bufW = static_cast<int>(m_buffer->width);
        const ClipRect &clip = m_clips.back();
        const int x0 = std::max(0, clip.left - dst_x);
        const int y0 = std::max(0, clip.top - dst_y);
        const int x1 = std::min(dst_w, clip.right - dst_x);
        const int y1 = std::min(dst_h, clip.bottom - dst_y);
        if (x0 >= x1 || y0 >= y1)
            return;

        // Nearest-neighbor scaling
        for (int y = y0; y < y1; y++)
        {
            const int src_y = std::min(static_cast<int>(static_cast<int64_t>(y) * img.height / dst_h), img.height - 1);
            const uint8_t *srcRow = &img.pixels[static_cast<size_t>(src_y) * img.width * 4];
            uint8_t *dstRow = &m_buffer->pixels[(static_cast<size_t>(dst_y + y) * bufW + dst_x) * 4];
            for (int x = x0; x < x1; x++)
            {
                const int src_x = std::min(static_cast<int>(static_cast<int64_t>(x) * img.width / dst_w), img.width - 1);
                const uint8_t *s = srcRow + src_x * 4;
                if (s[3] > 0)
                {
                    BlendPixel(dstRow + x * 4, s[0], s[1], s[2], s[3]);
                }
            }
        }
    }

    void draw_solid_fill(litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
                         const litehtml::web_color &color) override
    {
        const litehtml::position box = ToBuffer(layer.border_box);
        const CornerRadii radii = CornerRadii::From(layer.border_radius, m_buffer->pixelRatio);
        if (radii.IsZero())
        {
            DrawRect(box.x, box.y, box.width, box.height, color);
            return;
        }
        FillRoundedRect(box, radii, [&](float, float) { return color; });
    }

    void draw_linear_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
                              const litehtml::background_layer::linear_gradient &gradient) override
    {
        if (gradient.color_points.empty())
            return;

        // litehtml gives the gradient line in CSS pixels, from the top left of the page.
        const float ratio = m_buffer->pixelRatio;
        const float x0 = gradient.start.x * ratio;
        const float y0 = gradient.start.y * ratio;
        const float dx = gradient.end.x * ratio - x0;
        const float dy = gradient.end.y * ratio - y0;
        const float lenSq = dx * dx + dy * dy;

        FillRoundedRect(ToBuffer(layer.border_box), CornerRadii::From(layer.border_radius, m_buffer->pixelRatio), [&](float px, float py)
                        {
                            const float t = lenSq > 0.0f ? ((px - x0) * dx + (py - y0) * dy) / lenSq : 0.0f;
                            return SampleGradient(gradient.color_points, t);
                        });
    }

    void draw_radial_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
                              const litehtml::background_layer::radial_gradient &gradient) override
    {
        // Not drawn as a gradient yet: fill with the first stop.
        if (!gradient.color_points.empty())
        {
            const litehtml::web_color color = gradient.color_points[0].color;
            FillRoundedRect(ToBuffer(layer.border_box), CornerRadii::From(layer.border_radius, m_buffer->pixelRatio),
                            [&](float, float) { return color; });
        }
    }

    void draw_conic_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer &layer,
                             const litehtml::background_layer::conic_gradient &gradient) override
    {
        // Not drawn as a gradient yet: fill with the first stop.
        if (!gradient.color_points.empty())
        {
            const litehtml::web_color color = gradient.color_points[0].color;
            FillRoundedRect(ToBuffer(layer.border_box), CornerRadii::From(layer.border_radius, m_buffer->pixelRatio),
                            [&](float, float) { return color; });
        }
    }

    void draw_borders(litehtml::uint_ptr hdc, const litehtml::borders &borders,
                      const litehtml::position &draw_pos, bool root) override
    {
        const litehtml::position box = ToBuffer(draw_pos);
        // Rounded corners with the same border on every side: draw one anti-aliased ring.
        const CornerRadii radii = CornerRadii::From(borders.radius, m_buffer->pixelRatio);
        if (!radii.IsZero() && SameBorder(borders.top, borders.right) &&
            SameBorder(borders.top, borders.bottom) && SameBorder(borders.top, borders.left) &&
            borders.top.width > 0 && borders.top.color.alpha > 0)
        {
            DrawRoundedBorder(box, radii, BorderWidth(borders.top), borders.top.color);
            return;
        }

        if (borders.top.width > 0)
            DrawBorder(box, borders.top, 0);
        if (borders.right.width > 0)
            DrawBorder(box, borders.right, 1);
        if (borders.bottom.width > 0)
            DrawBorder(box, borders.bottom, 2);
        if (borders.left.width > 0)
            DrawBorder(box, borders.left, 3);
    }

    void set_caption(const char *caption) override {}
    void set_base_url(const char *base_url) override {}
    void link(const std::shared_ptr<litehtml::document> &doc, const litehtml::element::ptr &el) override {}
    void on_anchor_click(const char *url, const litehtml::element::ptr &el) override {}
    void on_mouse_event(const litehtml::element::ptr &el, litehtml::mouse_event event) override {}
    void set_cursor(const char *cursor) override {}
    void transform_text(litehtml::string &text, litehtml::text_transform tt) override {}
    void import_css(litehtml::string &text, const litehtml::string &url, litehtml::string &baseurl) override {}

    /// An element whose `overflow` isn't visible keeps what it holds inside its padding. Corners clip square.
    void set_clip(const litehtml::position &pos, const litehtml::border_radiuses &bdr_radius) override
    {
        const litehtml::position box = ToBuffer(pos);
        ClipRect clip = m_clips.back();
        clip.left = std::max(clip.left, static_cast<int>(std::floor(box.x)));
        clip.top = std::max(clip.top, static_cast<int>(std::floor(box.y)));
        clip.right = std::min(clip.right, static_cast<int>(std::ceil(box.x + box.width)));
        clip.bottom = std::min(clip.bottom, static_cast<int>(std::ceil(box.y + box.height)));
        m_clips.push_back(clip);
    }

    void del_clip() override
    {
        // litehtml calls this for inline elements too, without a set_clip before it. The buffer's own clip stays.
        if (m_clips.size() > 1)
        {
            m_clips.pop_back();
        }
    }

    void get_viewport(litehtml::position &viewport) const override
    {
        viewport.x = 0;
        viewport.y = 0;
        viewport.width = CssWidth();
        viewport.height = CssHeight();
    }

    std::shared_ptr<litehtml::element> create_element(const char *tag_name,
                                                      const litehtml::string_map &attributes,
                                                      const std::shared_ptr<litehtml::document> &doc) override
    {
        return nullptr;
    }

    void get_media_features(litehtml::media_features &media) const override
    {
        media.type = litehtml::media_type_screen;
        media.width = CssWidth();
        media.height = CssHeight();
        media.device_width = CssWidth();
        media.device_height = CssHeight();
        media.color = 8;
        media.monochrome = 0;
        media.color_index = 256;
        media.resolution = 96 * m_buffer->pixelRatio;
    }

    void get_language(litehtml::string &language, litehtml::string &culture) const override
    {
        language = "en";
        culture = "";
    }

    /**
     * @brief Extract interactive elements from the rendered document
     * @param eventHandlers Handlers captured with this document's HTML (may be null)
     * @return Elements sorted by z-index (stable, so DOM order breaks ties)
     */
    InteractiveElementList ExtractInteractiveElements(const EventHandlerMap *eventHandlers)
    {
        InteractiveElementList elements;
        if (!m_document || !eventHandlers || eventHandlers->empty())
        {
            return elements;
        }

        auto root = m_document->root();
        if (!root)
        {
            return elements;
        }

        TraverseElementForEvents(root, *eventHandlers, elements);

        // Hit-testing walks this list backwards, so later entries win. A stable
        // sort keeps DOM order among equal z-index values (children after parents).
        std::stable_sort(elements.begin(), elements.end(),
                         [](const InteractiveElement &a, const InteractiveElement &b)
                         {
                             return a.zIndex < b.zIndex;
                         });

        LOG_TRACE_L2("[SoftwareRenderer] Extracted {} interactive elements", elements.size());
        return elements;
    }

private:
    /// Page size in CSS pixels. litehtml lays out in these; everything drawn is scaled to buffer pixels.
    litehtml::pixel_t CssWidth() const { return m_buffer->width / m_buffer->pixelRatio; }
    litehtml::pixel_t CssHeight() const { return m_buffer->height / m_buffer->pixelRatio; }

    /// A CSS-pixel box in buffer pixels. Edges are rounded, not sizes, so boxes that touch still touch.
    litehtml::position ToBuffer(const litehtml::position &box) const
    {
        const float ratio = m_buffer->pixelRatio;
        if (ratio == 1.0f)
        {
            return box;
        }
        const float left = std::round(box.x * ratio);
        const float top = std::round(box.y * ratio);
        return litehtml::position(left, top, std::round((box.x + box.width) * ratio) - left,
                                  std::round((box.y + box.height) * ratio) - top);
    }

    /// Border width in buffer pixels. A border never rounds away.
    float BorderWidth(const litehtml::border &border) const
    {
        const float ratio = m_buffer->pixelRatio;
        return ratio == 1.0f ? static_cast<float>(border.width) : std::max(1.0f, std::round(border.width * ratio));
    }

    const FontInfo *FindFont(litehtml::uint_ptr hFont) const
    {
        auto it = m_fonts.find(hFont);
        return it == m_fonts.end() ? nullptr : it->second.get();
    }

    enum class FaceKind
    {
        Sans = 0,
        Mono = 1,
    };

    /// CSS families that ask for a fixed-width face; anything else uses the UI sans face.
    static FaceKind FaceKindForFamily(const std::string &family)
    {
        std::string lower(family);
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        static const char *const kMonoHints[] = {"mono", "consolas", "courier", "menlo", "monaco"};
        for (const char *hint : kMonoHints)
        {
            if (lower.find(hint) != std::string::npos)
                return FaceKind::Mono;
        }
        return FaceKind::Sans;
    }

    /// Open the first available font file of a kind (once per renderer).
    /// The sans face falls back to the mono face, so text draws if any font exists.
    FT_Face GetFace(FaceKind kind)
    {
        FaceSlot &slot = m_faces[static_cast<int>(kind)];
        if (slot.face)
        {
            return slot.face;
        }
        if (slot.lookupDone || !m_ft_library)
        {
            return kind == FaceKind::Sans ? GetFace(FaceKind::Mono) : nullptr;
        }
        slot.lookupDone = true;

        auto tryOpen = [&](const char *path) -> bool
        {
            std::ifstream probe(path, std::ios::binary);
            if (!probe.good())
                return false;
            if (FT_New_Face(m_ft_library, path, 0, &slot.face) == 0)
            {
                LOG_INFO("[SoftwareRenderer] Loaded {} font face: {}", kind == FaceKind::Mono ? "mono" : "UI", path);
                return true;
            }
            slot.face = nullptr;
            return false;
        };

        if (kind == FaceKind::Sans)
        {
            for (const char *path : kSansFontCandidates)
            {
                if (tryOpen(path))
                    return slot.face;
            }
            return GetFace(FaceKind::Mono);
        }

        for (const char *path : kFontCandidates)
        {
            if (tryOpen(path))
                return slot.face;
        }

        LOG_ERROR("[SoftwareRenderer] No usable font found; UI text will not be drawn");
        return nullptr;
    }

    /// Fonts are cached across documents and shared (no glyph copies per document).
    FontPtr GetOrLoadFont(const std::string &family, int size, int weight)
    {
        // Fonts differ only by face kind, bold and pixel size, so those form the key.
        const FaceKind kind = FaceKindForFamily(family);
        const bool bold = weight >= 600;
        const int cacheKey = ((static_cast<int>(kind) << 1) | (bold ? 1 : 0)) * 100000 + size;
        auto cached = m_fontCache.find(cacheKey);
        if (cached != m_fontCache.end())
        {
            return cached->second;
        }

        auto font = std::make_shared<FontInfo>();
        font->name = family;
        font->size = size;
        font->weight = weight;

        FT_Face face = GetFace(kind);
        if (face && FT_Set_Pixel_Sizes(face, 0, size) == 0)
        {
            auto glyphLoadStart = std::chrono::high_resolution_clock::now();

            font->ascent = static_cast<int>(face->size->metrics.ascender >> 6);
            font->descent = static_cast<int>(-(face->size->metrics.descender >> 6));

            for (int c = kFirstGlyph; c < kFirstGlyph + kGlyphCount; c++)
            {
                // NO_HINTING avoids glyph corruption from aggressive hinting
                if (FT_Load_Char(face, c, FT_LOAD_NO_HINTING))
                {
                    continue;
                }
                if (bold)
                {
                    FT_GlyphSlot_Embolden(face->glyph); // synthetic bold; widens the advance too
                }
                if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL))
                {
                    continue;
                }
                const FT_Bitmap &bitmap = face->glyph->bitmap;
                if (bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
                {
                    LOG_WARNING("[SoftwareRenderer] Unexpected pixel mode {} for char '{}', skipping",
                                bitmap.pixel_mode, static_cast<char>(c));
                    continue;
                }

                Glyph &glyph = font->glyphs[c - kFirstGlyph];
                glyph.present = true;
                glyph.width = static_cast<int>(bitmap.width);
                glyph.height = static_cast<int>(bitmap.rows);
                glyph.bearingX = face->glyph->bitmap_left;
                glyph.bearingY = face->glyph->bitmap_top;
                glyph.advance = static_cast<int>(face->glyph->advance.x >> 6);

                // Copy row-by-row: pitch may include padding or be negative (bottom-up).
                glyph.bitmap.resize(static_cast<size_t>(glyph.width) * glyph.height);
                if (!glyph.bitmap.empty())
                {
                    const int pitch = bitmap.pitch;
                    const bool flip = pitch < 0;
                    const int absPitch = std::abs(pitch);
                    for (int row = 0; row < glyph.height; row++)
                    {
                        const int srcRow = flip ? (glyph.height - 1 - row) : row;
                        std::memcpy(glyph.bitmap.data() + static_cast<size_t>(row) * glyph.width,
                                    bitmap.buffer + static_cast<size_t>(srcRow) * absPitch,
                                    glyph.width);
                    }
                }
                font->hasGlyphs = true;
            }

            auto glyphLoadDuration = std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::high_resolution_clock::now() - glyphLoadStart)
                                         .count();
            LOG_TRACE_L3("[SoftwareRenderer] Loaded glyphs at size {} in {}ms", size, glyphLoadDuration);
        }
        else
        {
            // No font: keep layout sane with estimated metrics; text is not drawn.
            font->ascent = static_cast<int>(size * 0.8f);
            font->descent = size - font->ascent;
        }

        m_fontCache[cacheKey] = font;
        return font;
    }

    /// Drop decoded images the latest document no longer references.
    void EvictUnusedImages()
    {
        for (auto it = m_imageCache.begin(); it != m_imageCache.end();)
        {
            if (m_usedImages.count(it->first) == 0)
                it = m_imageCache.erase(it);
            else
                ++it;
        }
    }

    void TraverseElementForEvents(const litehtml::element::ptr &elem,
                                  const EventHandlerMap &eventHandlers,
                                  InteractiveElementList &out)
    {
        if (!elem)
            return;

        // Hidden subtrees cannot be clicked.
        if (elem->css().get_display() == litehtml::display_none)
            return;

        const char *eventId = elem->get_attr("data-event-id");
        if (eventId && eventId[0] != '\0')
        {
            auto it = eventHandlers.find(eventId);
            if (it != eventHandlers.end() && elem->css().get_visibility() == litehtml::visibility_visible)
            {
                // Placement is the content box; include padding so the padding area is clickable.
                auto pos = elem->get_placement();
                auto padding = elem->css().get_padding();
                const int paddingLeft = static_cast<int>(padding.left.val());
                const int paddingRight = static_cast<int>(padding.right.val());
                const int paddingTop = static_cast<int>(padding.top.val());
                const int paddingBottom = static_cast<int>(padding.bottom.val());

                const litehtml::position box = ToBuffer(litehtml::position(
                    static_cast<int>(pos.x) - paddingLeft, static_cast<int>(pos.y) - paddingTop,
                    static_cast<int>(pos.width) + paddingLeft + paddingRight,
                    static_cast<int>(pos.height) + paddingTop + paddingBottom));

                InteractiveElement ie;
                ie.id = it->first;
                ie.x = static_cast<int>(box.x);
                ie.y = static_cast<int>(box.y);
                ie.width = static_cast<int>(box.width);
                ie.height = static_cast<int>(box.height);
                ie.handlers = it->second;
                // get_z_index() returns 0 for "auto", which means DOM order
                ie.zIndex = elem->css().get_z_index();

                if (ie.width > 0 && ie.height > 0)
                {
                    LOG_TRACE_L3("[SoftwareRenderer] Interactive element: id={}, bounds=({},{},{}x{}), z={}, handlers={}",
                                 ie.id, ie.x, ie.y, ie.width, ie.height, ie.zIndex, ie.handlers.size());
                    out.push_back(std::move(ie));
                }
            }
        }

        for (const auto &child : elem->children())
        {
            TraverseElementForEvents(child, eventHandlers, out);
        }
    }

    /// Circular corner radii in buffer pixels (elliptical radii use the smaller axis).
    struct CornerRadii
    {
        float tl = 0, tr = 0, br = 0, bl = 0;

        static CornerRadii From(const litehtml::border_radiuses &r, float pixelRatio)
        {
            CornerRadii out;
            out.tl = static_cast<float>(std::min(r.top_left_x, r.top_left_y)) * pixelRatio;
            out.tr = static_cast<float>(std::min(r.top_right_x, r.top_right_y)) * pixelRatio;
            out.br = static_cast<float>(std::min(r.bottom_right_x, r.bottom_right_y)) * pixelRatio;
            out.bl = static_cast<float>(std::min(r.bottom_left_x, r.bottom_left_y)) * pixelRatio;
            return out;
        }

        bool IsZero() const { return tl <= 0 && tr <= 0 && br <= 0 && bl <= 0; }

        /// Radii no larger than half the box, and never negative.
        CornerRadii Clamped(float w, float h) const
        {
            const float limit = std::max(0.0f, std::min(w, h) * 0.5f);
            return {std::clamp(tl, 0.0f, limit), std::clamp(tr, 0.0f, limit),
                    std::clamp(br, 0.0f, limit), std::clamp(bl, 0.0f, limit)};
        }

        CornerRadii Inset(float by) const
        {
            return {std::max(0.0f, tl - by), std::max(0.0f, tr - by),
                    std::max(0.0f, br - by), std::max(0.0f, bl - by)};
        }
    };

    static bool SameBorder(const litehtml::border &a, const litehtml::border &b)
    {
        return a.width == b.width && a.color == b.color && a.style == b.style;
    }

    /// Coverage (0..1) of the pixel centered at (x, y) by a rounded rectangle with edges l, t, r, b.
    static float RoundedRectCoverage(float x, float y, float l, float t, float r, float b, const CornerRadii &rad)
    {
        if (r < l || b < t)
            return 0.0f;

        float cx, cy, radius;
        if (x < l + rad.tl && y < t + rad.tl)
        {
            cx = l + rad.tl; cy = t + rad.tl; radius = rad.tl;
        }
        else if (x > r - rad.tr && y < t + rad.tr)
        {
            cx = r - rad.tr; cy = t + rad.tr; radius = rad.tr;
        }
        else if (x > r - rad.br && y > b - rad.br)
        {
            cx = r - rad.br; cy = b - rad.br; radius = rad.br;
        }
        else if (x < l + rad.bl && y > b - rad.bl)
        {
            cx = l + rad.bl; cy = b - rad.bl; radius = rad.bl;
        }
        else
        {
            const float cov = std::min({x - l + 0.5f, r - x + 0.5f, y - t + 0.5f, b - y + 0.5f});
            return std::clamp(cov, 0.0f, 1.0f);
        }

        const float d = std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy));
        return std::clamp(radius - d + 0.5f, 0.0f, 1.0f);
    }

    /// Color at position t (clamped to the first/last stop) along a gradient.
    static litehtml::web_color SampleGradient(const std::vector<litehtml::background_layer::color_point> &points, float t)
    {
        if (t <= points.front().offset)
            return points.front().color;
        if (t >= points.back().offset)
            return points.back().color;

        for (size_t i = 1; i < points.size(); ++i)
        {
            const auto &a = points[i - 1];
            const auto &b = points[i];
            if (t <= b.offset)
            {
                const float span = b.offset - a.offset;
                const float f = span > 0.0f ? (t - a.offset) / span : 1.0f;
                auto mix = [f](uint8_t ca, uint8_t cb)
                { return static_cast<uint8_t>(std::lround(ca + (static_cast<float>(cb) - ca) * f)); };
                return litehtml::web_color(mix(a.color.red, b.color.red), mix(a.color.green, b.color.green),
                                           mix(a.color.blue, b.color.blue), mix(a.color.alpha, b.color.alpha));
            }
        }
        return points.back().color;
    }

    /// Fill a (possibly rounded) box; colorAt(x, y) gives the color at each pixel center.
    template <typename ColorAt>
    void FillRoundedRect(const litehtml::position &box, const CornerRadii &radiiIn, ColorAt colorAt)
    {
        if (box.width <= 0 || box.height <= 0)
            return;
        const float l = static_cast<float>(box.x);
        const float t = static_cast<float>(box.y);
        const float r = l + static_cast<float>(box.width);
        const float b = t + static_cast<float>(box.height);
        const CornerRadii radii = radiiIn.Clamped(static_cast<float>(box.width), static_cast<float>(box.height));

        const int bufW = static_cast<int>(m_buffer->width);
        const ClipRect &clip = m_clips.back();
        const int x0 = std::max(clip.left, static_cast<int>(std::floor(l)));
        const int y0 = std::max(clip.top, static_cast<int>(std::floor(t)));
        const int x1 = std::min(clip.right, static_cast<int>(std::ceil(r)));
        const int y1 = std::min(clip.bottom, static_cast<int>(std::ceil(b)));

        for (int py = y0; py < y1; ++py)
        {
            uint8_t *row = &m_buffer->pixels[static_cast<size_t>(py) * bufW * 4];
            const float cy = static_cast<float>(py) + 0.5f;
            for (int px = x0; px < x1; ++px)
            {
                const float cx = static_cast<float>(px) + 0.5f;
                const float coverage = RoundedRectCoverage(cx, cy, l, t, r, b, radii);
                if (coverage <= 0.0f)
                    continue;
                const litehtml::web_color c = colorAt(cx, cy);
                const uint8_t a = static_cast<uint8_t>(std::lround(c.alpha * coverage));
                if (a > 0)
                    BlendPixel(row + px * 4, c.red, c.green, c.blue, a);
            }
        }
    }

    /// Anti-aliased ring of the given width just inside a rounded border box.
    void DrawRoundedBorder(const litehtml::position &box, const CornerRadii &radiiIn, float width, litehtml::web_color color)
    {
        if (box.width <= 0 || box.height <= 0)
            return;
        const float l = static_cast<float>(box.x);
        const float t = static_cast<float>(box.y);
        const float r = static_cast<float>(box.x + box.width);
        const float b = static_cast<float>(box.y + box.height);
        const CornerRadii outer = radiiIn.Clamped(static_cast<float>(box.width), static_cast<float>(box.height));
        const CornerRadii inner = outer.Inset(width);

        const int bufW = static_cast<int>(m_buffer->width);
        const ClipRect &clip = m_clips.back();
        const int x0 = std::max(clip.left, static_cast<int>(box.x));
        const int y0 = std::max(clip.top, static_cast<int>(box.y));
        const int x1 = std::min(clip.right, static_cast<int>(box.x + box.width));
        const int y1 = std::min(clip.bottom, static_cast<int>(box.y + box.height));

        for (int py = y0; py < y1; ++py)
        {
            uint8_t *row = &m_buffer->pixels[static_cast<size_t>(py) * bufW * 4];
            const float cy = static_cast<float>(py) + 0.5f;
            for (int px = x0; px < x1; ++px)
            {
                const float cx = static_cast<float>(px) + 0.5f;
                const float outerCov = RoundedRectCoverage(cx, cy, l, t, r, b, outer);
                if (outerCov <= 0.0f)
                    continue;
                const float innerCov = RoundedRectCoverage(cx, cy, l + width, t + width, r - width, b - width, inner);
                const float coverage = outerCov * (1.0f - innerCov);
                const uint8_t a = static_cast<uint8_t>(std::lround(color.alpha * coverage));
                if (a > 0)
                    BlendPixel(row + px * 4, color.red, color.green, color.blue, a);
            }
        }
    }

    void DrawRect(int x, int y, int width, int height, litehtml::web_color color)
    {
        if (color.alpha == 0)
            return;

        // Clamp to the clip (64-bit math so huge boxes can't overflow)
        const int64_t bufW = m_buffer->width;
        const ClipRect &clip = m_clips.back();
        const int64_t left = std::max<int64_t>(x, clip.left);
        const int64_t top = std::max<int64_t>(y, clip.top);
        const int64_t right = std::min<int64_t>(static_cast<int64_t>(x) + width, clip.right);
        const int64_t bottom = std::min<int64_t>(static_cast<int64_t>(y) + height, clip.bottom);
        if (left >= right || top >= bottom)
            return;

        const uint8_t r = color.red;
        const uint8_t g = color.green;
        const uint8_t b = color.blue;
        const uint8_t a = color.alpha;

        for (int64_t py = top; py < bottom; py++)
        {
            uint8_t *pixel = &m_buffer->pixels[static_cast<size_t>(py * bufW + left) * 4];
            for (int64_t px = left; px < right; px++, pixel += 4)
            {
                BlendPixel(pixel, r, g, b, a);
            }
        }
    }

    void DrawBorder(const litehtml::position &pos, const litehtml::border &border, int side)
    {
        const int bw = static_cast<int>(BorderWidth(border));
        if (bw <= 0)
            return;

        const int px = static_cast<int>(pos.x);
        const int py = static_cast<int>(pos.y);
        const int pw = static_cast<int>(pos.width);
        const int ph = static_cast<int>(pos.height);

        switch (side)
        {
        case 0: DrawRect(px, py, pw, bw, border.color); break;           // top
        case 1: DrawRect(px + pw - bw, py, bw, ph, border.color); break; // right
        case 2: DrawRect(px, py + ph - bw, pw, bw, border.color); break; // bottom
        case 3: DrawRect(px, py, bw, ph, border.color); break;           // left
        default: break;
        }
    }

    /// The part of the buffer that may be drawn to, in buffer pixels.
    struct ClipRect
    {
        int left = 0, top = 0, right = 0, bottom = 0;
    };

    FrameBuffer *m_buffer;
    std::vector<ClipRect> m_clips; ///< The whole buffer, then one for each clipping element being drawn
    FT_Library m_ft_library = nullptr;
    struct FaceSlot
    {
        FT_Face face = nullptr;
        bool lookupDone = false;
    };
    std::array<FaceSlot, 2> m_faces; // indexed by FaceKind
    std::map<litehtml::uint_ptr, FontPtr> m_fonts;  // Live font handles for the current document
    std::map<int, FontPtr> m_fontCache;             // Loaded fonts by face kind, bold and pixel size
    litehtml::uint_ptr m_next_font_id = 1;

    // Decoded images (data URIs), evicted when no longer referenced
    std::map<std::string, ImageData> m_imageCache;
    std::unordered_set<std::string> m_usedImages;

    // IMPORTANT: m_document must be declared AFTER m_fonts/m_fontCache
    // because its destructor calls delete_font() which needs those maps
    litehtml::document::ptr m_document;
};

// ============================================================================
// HTMLRendererMT Implementation
// ============================================================================

void HTMLRendererMT::Initialize(int width, int height)
{
    if (m_renderThread)
    {
        LOG_WARNING("[HTMLRendererMT] Initialize called while already running; ignoring");
        return;
    }

    m_width = std::max(1, width);
    m_height = std::max(1, height);
    m_pixelRatio = 1.0f;
    m_isShutdown = false;

    LOG_INFO("[HTMLRendererMT] Initializing multi-threaded HTML renderer");

    try
    {
        const size_t bufferSize = static_cast<size_t>(m_width) * m_height * 4;
        {
            std::lock_guard<std::mutex> lock(m_bufferMutex);
            m_frontBuffer.width = m_width;
            m_frontBuffer.height = m_height;
            m_frontBuffer.pixelRatio = 1.0f;
            m_frontBuffer.frameNumber = 0;
            m_frontBuffer.pixels.assign(bufferSize, 0);
            m_frontHTMLRevision = 0;
        }

        m_backBuffer.width = m_width;
        m_backBuffer.height = m_height;
        m_backBuffer.pixelRatio = 1.0f;
        m_backBuffer.frameNumber = 0;
        m_backBuffer.pixels.assign(bufferSize, 0);
        m_lastFrameNumber = 0;

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_pendingHTML.clear();
            m_pendingHandlers.reset();
            m_pendingInspector.reset();
            m_lastSubmittedHTML.clear();
            m_lastSubmittedHandlers.reset();
            m_hasNewHTML = false;
            m_needsResize = false;
        }

        SetupGL();

        // Start render thread
        m_running = true;
        m_renderThread = std::make_unique<std::thread>(&HTMLRendererMT::RenderThreadLoop, this);

        LOG_INFO("[HTMLRendererMT] Initialization complete");
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("[HTMLRendererMT] Initialization failed: {}", e.what());
        Shutdown();
        throw;
    }
}

void HTMLRendererMT::SetupGL()
{
    m_compositeShader = new Shader(Game::GetInstance().conf.ResourcePath + "shaders/Composite.shader");

    glGenTextures(1, &m_texture);
    m_textureWidth = 0;
    m_textureHeight = 0;
    EnsureTextureSize(static_cast<uint32_t>(m_width), static_cast<uint32_t>(m_height));

    glGenVertexArrays(1, &m_quadVAO);
    glGenBuffers(1, &m_quadVBO);
    glBindVertexArray(m_quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, m_quadVBO);
    glBufferData(GL_ARRAY_BUFFER, 24 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)(2 * sizeof(float)));
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

    UpdateQuadGeometry();
}

void HTMLRendererMT::EnsureTextureSize(uint32_t width, uint32_t height)
{
    if (!m_texture || width == 0 || height == 0 || (width == m_textureWidth && height == m_textureHeight))
    {
        return;
    }

    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    m_textureWidth = width;
    m_textureHeight = height;
}

void HTMLRendererMT::UpdateQuadGeometry()
{
    const float w = static_cast<float>(m_width);
    const float h = static_cast<float>(m_height);
    m_projection = glm::ortho(0.0f, w, h, 0.0f, -1.0f, 1.0f);

    // Screen-space quad; texture (0,0) is the top-left of the UI.
    const float quadVertices[] = {
        0.0f, 0.0f, 0.0f, 0.0f, // top-left
        0.0f, h, 0.0f, 1.0f,    // bottom-left
        w, h, 1.0f, 1.0f,       // bottom-right

        0.0f, 0.0f, 0.0f, 0.0f, // top-left
        w, h, 1.0f, 1.0f,       // bottom-right
        w, 0.0f, 1.0f, 0.0f     // top-right
    };

    if (m_quadVBO)
    {
        glBindBuffer(GL_ARRAY_BUFFER, m_quadVBO);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(quadVertices), quadVertices);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
}

void HTMLRendererMT::LoadHTML(const std::string &html)
{
    LoadHTMLAndGetRevision(html);
}

std::uint64_t HTMLRendererMT::LoadHTMLAndGetRevision(const std::string &html)
{
    // Capture the handlers that belong to this HTML so the render thread never
    // pairs a document with handlers from a different evaluation.
    std::shared_ptr<const EventHandlerMap> handlers;
    {
        std::lock_guard<std::mutex> lock(m_eventHandlersMutex);
        handlers = m_eventHandlers;
    }

    std::uint64_t revision = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        // Callers push HTML every tick even when nothing changed; re-laying out
        // an identical document is wasted work on the render thread.
        if (m_nextHTMLRevision > 0 && handlers == m_lastSubmittedHandlers && html == m_lastSubmittedHTML)
        {
            LOG_TRACE_L3("[HTMLRendererMT] LoadHTML skipped: identical to revision {}", m_nextHTMLRevision);
            return m_nextHTMLRevision;
        }

        m_pendingHTML = html;
        m_pendingHandlers = handlers;
        m_pendingInspector = m_inspector;
        m_lastSubmittedHTML = html;
        m_lastSubmittedHandlers = handlers;
        m_hasNewHTML = true;
        revision = ++m_nextHTMLRevision;
        m_pendingHTMLRevision = revision;
    }
    m_cv.notify_one();

    LOG_TRACE_L2("[HTMLRendererMT] LoadHTML revision {} queued ({} bytes)", revision, html.size());
    return revision;
}

void HTMLRendererMT::SetInspector(Inspector inspector)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_inspector = std::make_shared<const Inspector>(std::move(inspector));
}

bool HTMLRendererMT::WaitForHTMLRevision(std::uint64_t revision, std::chrono::milliseconds timeout) const
{
    if (revision == 0)
    {
        return false;
    }
    std::unique_lock<std::mutex> lock(m_bufferMutex);
    const bool completed = m_frameCv.wait_for(lock, timeout, [this, revision]
    {
        return m_frontHTMLRevision >= revision || !m_running.load();
    });
    return completed && m_frontHTMLRevision == revision;
}

void HTMLRendererMT::UpdateHTML(const std::string &html)
{
    LoadHTML(html);
}

void HTMLRendererMT::Render()
{
    if (!m_compositeShader)
        return;

    // Upload a new frame if one was published
    {
        std::lock_guard<std::mutex> lock(m_bufferMutex);
        if (m_frontBuffer.frameNumber != m_lastFrameNumber)
        {
            LOG_TRACE_L2("[HTMLRendererMT] Uploading new frame {} (was {})", m_frontBuffer.frameNumber, m_lastFrameNumber);
            UpdateTextureFromPixelBuffer();
            m_lastFrameNumber = m_frontBuffer.frameNumber;
        }
    }

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    m_compositeShader->Use();
    m_compositeShader->SetMat4("projection", m_projection);
    m_compositeShader->SetInt("screenTexture", 0);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_texture);

    glBindVertexArray(m_quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
}

void HTMLRendererMT::UpdateTextureFromPixelBuffer()
{
    // Coordinate system (top-left origin throughout):
    // litehtml row 0 = buffer row 0 = texture v=0 = top of the screen quad.
    const uint32_t width = m_frontBuffer.width;
    const uint32_t height = m_frontBuffer.height;
    if (width == 0 || height == 0 || m_frontBuffer.pixels.size() < static_cast<size_t>(width) * height * 4)
    {
        return;
    }

    // The published frame may still be at the pre-resize size; size the texture
    // to the frame (the quad stretches it until the resized frame arrives).
    EnsureTextureSize(width, height);

    glBindTexture(GL_TEXTURE_2D, m_texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, m_frontBuffer.pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);
}

void HTMLRendererMT::Resize(int width, int height)
{
    // Minimized windows report 0x0; keep the last good size instead of
    // creating empty buffers and a degenerate projection.
    if (width <= 0 || height <= 0)
    {
        LOG_DEBUG("[HTMLRendererMT] Ignoring resize to {}x{}", width, height);
        return;
    }
    if (width == m_width && height == m_height)
    {
        return;
    }

    LOG_INFO("[HTMLRendererMT] Resize to {}x{}", width, height);

    m_width = width;
    m_height = height;
    UpdateQuadGeometry();
    RequestLayout();
}

void HTMLRendererMT::SetPixelRatio(float ratio)
{
    if (ratio <= 0.0f || ratio == m_pixelRatio)
    {
        return;
    }
    LOG_INFO("[HTMLRendererMT] {} buffer pixels per CSS pixel", ratio);
    m_pixelRatio = ratio;
    RequestLayout();
}

void HTMLRendererMT::RequestLayout()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_newWidth = m_width;
        m_newHeight = m_height;
        m_newPixelRatio = m_pixelRatio;
        m_needsResize = true;
        if (m_nextHTMLRevision > 0)
        {
            // The page looks different now, so whoever waits for it waits for this layout too.
            m_pendingHTMLRevision = ++m_nextHTMLRevision;
        }
    }
    m_cv.notify_one();
}

void HTMLRendererMT::Shutdown()
{
    if (m_isShutdown)
        return; // Already shut down
    m_isShutdown = true;

    LOG_INFO("[HTMLRendererMT] Shutting down");

    if (m_renderThread)
    {
        // Flip the flag under the mutex the render thread waits on; otherwise the
        // notify can land between its predicate check and its wait (lost wakeup)
        // and join() would hang forever.
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_running = false;
        }
        m_cv.notify_all();
        {
            std::lock_guard<std::mutex> lock(m_bufferMutex);
        }
        m_frameCv.notify_all();

        if (m_renderThread->joinable())
        {
            m_renderThread->join();
        }
        m_renderThread.reset();
    }
    m_running = false;

    {
        std::lock_guard<std::mutex> lock(m_interactiveElementsMutex);
        m_frontInteractiveElements.reset();
    }
    m_lastHoveredElement.clear();
    m_mouseCaptureElement.clear();
    m_mouseCaptureHandler.clear();
    m_mouseCaptureButton = -1;

    // Clean up OpenGL resources
    if (m_texture)
    {
        glDeleteTextures(1, &m_texture);
        m_texture = 0;
    }
    m_textureWidth = 0;
    m_textureHeight = 0;
    if (m_quadVAO)
    {
        glDeleteVertexArrays(1, &m_quadVAO);
        m_quadVAO = 0;
    }
    if (m_quadVBO)
    {
        glDeleteBuffers(1, &m_quadVBO);
        m_quadVBO = 0;
    }
    if (m_compositeShader)
    {
        delete m_compositeShader;
        m_compositeShader = nullptr;
    }

    LOG_INFO("[HTMLRendererMT] Shutdown complete");
}

void HTMLRendererMT::RenderThreadLoop()
{
    LOG_INFO("[RenderThread] Starting");

    SoftwareRenderer renderer(&m_backBuffer);

    std::string currentHTML;
    std::shared_ptr<const EventHandlerMap> currentHandlers;
    std::shared_ptr<const Inspector> currentInspector;
    std::uint64_t currentHTMLRevision = 0;
    bool needsRender = false;

    while (true)
    {
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [this]
                      { return !m_running || m_hasNewHTML || m_needsResize; });

            if (!m_running)
                break;

            if (m_needsResize)
            {
                m_backBuffer.width = static_cast<uint32_t>(m_newWidth);
                m_backBuffer.height = static_cast<uint32_t>(m_newHeight);
                m_backBuffer.pixelRatio = m_newPixelRatio;
                m_needsResize = false;
                currentHTMLRevision = m_pendingHTMLRevision;
                needsRender = !currentHTML.empty();
            }

            if (m_hasNewHTML)
            {
                currentHTML.swap(m_pendingHTML);
                m_pendingHTML.clear();
                currentHandlers = std::move(m_pendingHandlers);
                currentInspector = std::move(m_pendingInspector);
                currentHTMLRevision = m_pendingHTMLRevision;
                m_hasNewHTML = false;
                needsRender = true;
            }
        }

        if (!needsRender || currentHTML.empty())
        {
            continue;
        }
        needsRender = false;

        try
        {
            auto renderStart = std::chrono::high_resolution_clock::now();

            // Buffers swap every frame, so the back buffer may be the stale size.
            const size_t bufferSize = static_cast<size_t>(m_backBuffer.width) * m_backBuffer.height * 4;
            if (m_backBuffer.pixels.size() != bufferSize)
            {
                m_backBuffer.pixels.assign(bufferSize, 0);
            }

            renderer.RenderHTML(currentHTML, currentInspector.get());
            auto elements = std::make_shared<const InteractiveElementList>(
                renderer.ExtractInteractiveElements(currentHandlers.get()));

            {
                // Before the frame: whoever waits for its revision goes on to look for elements.
                std::lock_guard<std::mutex> lock(m_interactiveElementsMutex);
                m_frontInteractiveElements = std::move(elements);
            }
            uint64_t newFrameNumber;
            {
                std::lock_guard<std::mutex> lock(m_bufferMutex);
                std::swap(m_frontBuffer, m_backBuffer);
                m_nextFrameNumber++;
                m_frontBuffer.frameNumber = m_nextFrameNumber;
                m_frontHTMLRevision = currentHTMLRevision;
                newFrameNumber = m_frontBuffer.frameNumber;

                // Keep the back buffer's target size: the swap handed us the old front buffer.
                m_backBuffer.width = m_frontBuffer.width;
                m_backBuffer.height = m_frontBuffer.height;
                m_backBuffer.pixelRatio = m_frontBuffer.pixelRatio;
            }
            m_frameCv.notify_all();

            auto renderDuration = std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::high_resolution_clock::now() - renderStart)
                                      .count();
            LOG_TRACE_L2("[RenderThread] Render complete, frame {} ({}ms)", newFrameNumber, renderDuration);
        }
        catch (const std::exception &e)
        {
            // An exception escaping a std::thread terminates the process.
            LOG_ERROR("[RenderThread] Render failed: {}", e.what());
        }
        catch (...)
        {
            LOG_ERROR("[RenderThread] Render failed with unknown exception");
        }
    }

    LOG_INFO("[RenderThread] Exiting");
}

glm::vec2 HTMLRendererMT::WindowToFramebuffer(float windowX, float windowY) const
{
    const glm::vec2 windowSize = WindowManager::GetInstance().GetSize();
    if (windowSize.x <= 0 || windowSize.y <= 0)
    {
        return glm::vec2(windowX, windowY);
    }

    const float scaleX = (float)m_width / windowSize.x;
    const float scaleY = (float)m_height / windowSize.y;
    return glm::vec2(windowX * scaleX, windowY * scaleY);
}

HTMLRendererMT::InteractiveSnapshot HTMLRendererMT::GetInteractiveSnapshot() const
{
    std::lock_guard<std::mutex> lock(m_interactiveElementsMutex);
    return m_frontInteractiveElements;
}

bool HTMLRendererMT::DispatchToElement(const InteractiveElement &elem, const char *eventType,
                                       float x, float y, int button) const
{
    auto handlerIt = elem.handlers.find(eventType);
    if (handlerIt == elem.handlers.end())
    {
        return false;
    }

    ReactiveUI::EventData eventData;
    // Handlers work in the page's own units, so a drag of 10 is 10 CSS pixels on any display.
    eventData.x = x / m_pixelRatio;
    eventData.y = y / m_pixelRatio;
    eventData.button = button;
    eventData.across = elem.width > 0 ? (x - static_cast<float>(elem.x)) / static_cast<float>(elem.width) : 0.0f;
    eventData.down = elem.height > 0 ? (y - static_cast<float>(elem.y)) / static_cast<float>(elem.height) : 0.0f;
    eventData.elemId = elem.id;
    eventData.eventType = eventType;

    ReactiveUI::GetInstance().DispatchEvent(eventType, handlerIt->second, eventData);
    return true;
}

const HTMLRendererMT::InteractiveElement *HTMLRendererMT::FindCaptured(const InteractiveSnapshot &elements) const
{
    if (m_mouseCaptureElement.empty() || !elements)
    {
        return nullptr;
    }
    const InteractiveElement *captured = nullptr;
    for (const auto &elem : *elements)
    {
        const auto handler = elem.handlers.find("mousedown");
        if (handler == elem.handlers.end() || handler->second != m_mouseCaptureHandler)
        {
            continue;
        }
        if (elem.id == m_mouseCaptureElement)
        {
            return &elem;
        }
        captured = captured ? captured : &elem;
    }
    return captured;
}

bool HTMLRendererMT::HandleClickEvent(float x, float y, int button)
{
    glm::vec2 fb = WindowToFramebuffer(x, y);
    InteractiveSnapshot elements = GetInteractiveSnapshot();
    if (!elements)
    {
        return false;
    }

    LOG_DEBUG("[HTMLRendererMT] HandleClickEvent: fb ({}, {}), {} interactive elements", fb.x, fb.y, elements->size());

    // Highest z-index (last) first; fall through elements without a click handler.
    for (auto it = elements->rbegin(); it != elements->rend(); ++it)
    {
        if (it->Contains(fb.x, fb.y) && DispatchToElement(*it, "click", fb.x, fb.y, button))
        {
            LOG_DEBUG("[HTMLRendererMT] Click dispatched to '{}'", it->id);
            return true;
        }
    }
    return false;
}

bool HTMLRendererMT::HandleMouseButtonEvent(float x, float y, int button, int action)
{
    const char *eventType = nullptr;
    if (action == InputActions::Press)
        eventType = "mousedown";
    else if (action == InputActions::Release)
        eventType = "mouseup";
    else
        return false;

    glm::vec2 fb = WindowToFramebuffer(x, y);
    InteractiveSnapshot elements = GetInteractiveSnapshot();
    bool handled = false;

    if (elements)
    {
        // Primary target: topmost element under the cursor.
        for (auto it = elements->rbegin(); it != elements->rend(); ++it)
        {
            if (it->Contains(fb.x, fb.y))
            {
                handled = DispatchToElement(*it, eventType, fb.x, fb.y, button);
                if (handled && action == InputActions::Press)
                {
                    // Capture for a matching mouseup even if the cursor leaves the element.
                    m_mouseCaptureElement = it->id;
                    m_mouseCaptureHandler = it->handlers.at("mousedown");
                    m_mouseCaptureButton = button;
                }
                break;
            }
        }

        // Released outside the element: deliver mouseup to the captured element.
        const InteractiveElement *captured = FindCaptured(elements);
        if (!handled && action == InputActions::Release && captured && m_mouseCaptureButton == button)
        {
            handled = DispatchToElement(*captured, eventType, fb.x, fb.y, button);
        }
    }

    if (action == InputActions::Release)
    {
        m_mouseCaptureElement.clear();
        m_mouseCaptureHandler.clear();
        m_mouseCaptureButton = -1;
    }

    return handled;
}

bool HTMLRendererMT::TryGetInteractiveElementBounds(const std::string &elemId, int &x, int &y, int &width, int &height) const
{
    InteractiveSnapshot elements = GetInteractiveSnapshot();
    if (!elements)
        return false;

    for (const auto &elem : *elements)
    {
        if (elem.id == elemId)
        {
            x = elem.x;
            y = elem.y;
            width = elem.width;
            height = elem.height;
            return true;
        }
    }
    return false;
}

bool HTMLRendererMT::TryFindInteractiveElementBoundsByHandler(const std::string &eventType,
                                                              const std::string &handlerExpr,
                                                              int &x,
                                                              int &y,
                                                              int &width,
                                                              int &height) const
{
    InteractiveSnapshot elements = GetInteractiveSnapshot();
    if (!elements)
        return false;

    for (const auto &elem : *elements)
    {
        auto it = elem.handlers.find(eventType);
        if (it != elem.handlers.end() && it->second == handlerExpr)
        {
            x = elem.x;
            y = elem.y;
            width = elem.width;
            height = elem.height;
            return true;
        }
    }
    return false;
}

bool HTMLRendererMT::HasCompletedFirstRender() const
{
    std::lock_guard<std::mutex> lock(m_bufferMutex);
    return m_frontBuffer.frameNumber > 0;
}

void HTMLRendererMT::UpdateHoverState(float x, float y)
{
    glm::vec2 fb = WindowToFramebuffer(x, y);
    InteractiveSnapshot elements = GetInteractiveSnapshot();

    // Topmost element under the cursor
    const InteractiveElement *hovered = nullptr;
    if (elements)
    {
        for (auto it = elements->rbegin(); it != elements->rend(); ++it)
        {
            if (it->Contains(fb.x, fb.y))
            {
                hovered = &*it;
                break;
            }
        }
    }
    const std::string newHoveredElement = hovered ? hovered->id : std::string();

    if (newHoveredElement != m_lastHoveredElement)
    {
        // mouseout/mouseleave on the old element (if it still exists in this frame)
        if (!m_lastHoveredElement.empty() && elements)
        {
            for (const auto &elem : *elements)
            {
                if (elem.id == m_lastHoveredElement)
                {
                    DispatchToElement(elem, "mouseout", fb.x, fb.y, -1);
                    DispatchToElement(elem, "mouseleave", fb.x, fb.y, -1);
                    break;
                }
            }
        }

        // mouseover/mouseenter on the new element
        if (hovered)
        {
            DispatchToElement(*hovered, "mouseover", fb.x, fb.y, -1);
            DispatchToElement(*hovered, "mouseenter", fb.x, fb.y, -1);
        }

        // TODO: CSS :hover pseudo-class support requires litehtml API integration.
        m_lastHoveredElement = newHoveredElement;
    }

    // A pressed element keeps getting moves outside its bounds, so a drag doesn't end at its edge.
    const InteractiveElement *captured = FindCaptured(elements);
    const InteractiveElement *moved = captured && captured->handlers.count("mousemove") > 0 ? captured : hovered;
    if (moved)
    {
        DispatchToElement(*moved, "mousemove", fb.x, fb.y, -1);
    }
}
