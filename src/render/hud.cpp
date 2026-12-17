// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/hud.h"

#include <algorithm>
#include <vector>

#include "render/mesh.h"
#include "render/shader.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#elif defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4505 4018 4244)
#endif
#include "stb/stb_easy_font.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace render {

namespace {
constexpr int kFloats = 7;  // x y z r g b a
}

Hud::~Hud()
{
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void Hud::init()
{
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    const GLsizei stride = kFloats * sizeof(float);
    glEnableVertexAttribArray(kAttribPosition);
    glVertexAttribPointer(kAttribPosition, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(kAttribColor);
    glVertexAttribPointer(kAttribColor, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(3 * sizeof(float)));
    glBindVertexArray(0);
}

void Hud::begin(float width, float height)
{
    width_ = width;
    height_ = height;
    vertices_.clear();
}

void Hud::quad(const glm::vec2& a, const glm::vec2& b, const glm::vec2& c, const glm::vec2& d, const glm::vec4& col)
{
    const glm::vec2 pts[6] = { a, b, c, a, c, d };
    for (const glm::vec2& p : pts)
        vertices_.insert(vertices_.end(), { p.x, p.y, 0.0f, col.r, col.g, col.b, col.a });
}

void Hud::rect(float x, float y, float w, float h, const glm::vec4& color)
{
    quad({ x, y }, { x + w, y }, { x + w, y + h }, { x, y + h }, color);
}

void Hud::panel(float x, float y, float w, float h, float alpha)
{
    const float b = 2.0f;
    rect(x, y, w, h, glm::vec4(0.04f, 0.07f, 0.05f, alpha));
    const glm::vec4 border(0.85f, 0.80f, 0.45f, alpha * 0.9f);
    rect(x, y, w, b, border);
    rect(x, y + h - b, w, b, border);
    rect(x, y, b, h, border);
    rect(x + w - b, y, b, h, border);
}

float Hud::textWidth(const std::string& s, float scale) const
{
    std::string copy = s;
    return static_cast<float>(stb_easy_font_width(copy.data())) * scale;
}

void Hud::text(float x, float y, const std::string& s, float scale, const glm::vec4& color, bool shadow)
{
    std::string copy = s;
    static std::vector<char> buf(1 << 17);
    const int quads = stb_easy_font_print(0.0f, 0.0f, copy.data(), nullptr, buf.data(), static_cast<int>(buf.size()));

    auto emit = [&](float ox, float oy, const glm::vec4& col) {
        for (int q = 0; q < quads; ++q) {
            glm::vec2 p[4];
            for (int k = 0; k < 4; ++k) {
                const float* v = reinterpret_cast<const float*>(buf.data() + (q * 4 + k) * 16);
                p[k] = glm::vec2(ox + v[0] * scale, oy + v[1] * scale);
            }
            quad(p[0], p[1], p[2], p[3], col);
        }
    };
    if (shadow) {
        const float o = std::max(1.0f, scale * 0.6f);
        emit(x + o, y + o, glm::vec4(0.0f, 0.0f, 0.0f, color.a * 0.75f));
    }
    emit(x, y, color);
}

void Hud::end(Shader& shader)
{
    if (vertices_.empty()) return;
    shader.use();
    shader.set("uScreen", glm::vec2(width_, height_));
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices_.size() * sizeof(float)), vertices_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices_.size() / kFloats));
    glBindVertexArray(0);
}

} // namespace render
