#pragma once

#ifndef ESPRESSO
#include "graphics.hpp"
#endif
#include "course.hpp"

#include <array>
#include <filesystem>
#include <initializer_list>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

inline constexpr glm::vec2 uiSize{1280.0f, 720.0f};
inline constexpr char gameTitle[] = "MMORP Racer";
inline constexpr glm::vec4 uiAccentBlue{0.16f, 0.50f, 0.98f, 1.0f};
enum class UiFont { Label, Display, SpectralSpeed };

struct UiBox {
    float x, y, w, h;
    bool contains(glm::vec2 p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
    glm::vec2 center() const { return {x + w * 0.5f, y + h * 0.5f}; }
};

class UiDraw {
public:
#ifdef ESPRESSO
    explicit UiDraw(std::vector<struct RasterVertex>& batch): vertices(batch) {}
    float zoom=1;
    glm::vec2 offset{0};
#else
    explicit UiDraw(const std::filesystem::path& assets);
    ~UiDraw();
#endif
    UiDraw(const UiDraw&) = delete;
    UiDraw& operator=(const UiDraw&) = delete;

    void begin(int width, int height);
    glm::vec2 fromScreen(glm::vec2 p) const;
    glm::vec2 toScreen(glm::vec2 p) const;
    UiBox viewportBounds() const;
    void finish();
    void rect(UiBox box, glm::vec4 color);
    void scrim(glm::vec4 color);
    void mapPreview(UiBox box, Course course);
    void gradient(UiBox box, glm::vec4 top, glm::vec4 bottom);
    void roundedGradient(UiBox box, float radius, glm::vec4 start, glm::vec4 end, bool horizontal = false);
    void beveled(UiBox box, float radius, glm::vec4 top, glm::vec4 bottom,
                 glm::vec4 rimTop, glm::vec4 rimBottom);
    void bloom(UiBox source, glm::vec4 color);
    void rounded(UiBox box, float radius, glm::vec4 color);
    void line(glm::vec2 from, glm::vec2 to, float thickness, glm::vec4 color);
    void arc(glm::vec2 center, glm::vec2 radius, float start, float end, float thickness, glm::vec4 color);
    void arcGradient(glm::vec2 center, glm::vec2 radius, float start, float end, float thickness,
                     glm::vec4 startColor, glm::vec4 endColor);
    void circle(glm::vec2 center, float radius, glm::vec4 color);
    void poly(std::initializer_list<glm::vec2> points, glm::vec4 color);
    void text(std::string_view value, glm::vec2 top, float size, glm::vec4 color, UiFont font = UiFont::Label);
    float measure(std::string_view value, float size, UiFont font = UiFont::Label) const;

private:
#ifdef ESPRESSO
    std::vector<struct RasterVertex>& vertices;
    RasterVertex vertex(glm::vec2 p,glm::vec4 c) const;
    void quad(glm::vec2 a,glm::vec2 b,glm::vec2 c,glm::vec2 d,glm::vec4 lo,glm::vec4 hi);
#else
    struct Vertex {
        glm::vec2 position, uv;
        glm::vec4 color;
        float preview = 0.0f;
    };
    struct Glyph {
        glm::vec4 bounds, uv;
        float advance = 0.0f;
    };
    void quad(const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& d);
    void triangle(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec4 color);
    void drawVertices(const std::vector<Vertex>& vertices) const;
    void drawBloom();
    void resizeBloom(glm::ivec2 size);

    std::array<std::array<Glyph, 96>, 3> glyphs_{};
    std::vector<Vertex> vertices_, lights_;
    glm::vec2 viewport_{uiSize}, origin_{0.0f};
    glm::ivec2 bloomSize_{0};
    float scale_ = 1.0f;
    GLuint program_ = 0, vao_ = 0, buffer_ = 0, atlas_ = 0;
    GLuint previews_ = 0;
    glm::vec2 previewTexel_{0.0f};
    GLuint blurProgram_ = 0;
    std::array<GLuint, 2> bloomFrames_{}, bloomTextures_{};
    GLint viewportUniform_ = -1, scaleUniform_ = -1, originUniform_ = -1;
    GLint blurStep_ = -1;
#endif
};
