// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "render/gl.h"

namespace render {

class Shader;

// Immediate-mode 2D overlay: rectangles and text (stb_easy_font), in pixels
// with the origin at the top left corner.
class Hud
{
public:
    ~Hud();
    void init();

    void begin(float width, float height);
    void rect(float x, float y, float w, float h, const glm::vec4& color);
    // Rounded-looking panel: a rectangle with a thin border.
    void panel(float x, float y, float w, float h, float alpha = 0.55f);
    void text(float x, float y, const std::string& s, float scale, const glm::vec4& color, bool shadow = true);
    float textWidth(const std::string& s, float scale) const;
    float lineHeight(float scale) const { return 10.0f * scale; }
    void end(Shader& shader);

private:
    void quad(const glm::vec2& a, const glm::vec2& b, const glm::vec2& c, const glm::vec2& d, const glm::vec4& color);

    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    std::vector<float> vertices_;
    float width_ = 1.0f;
    float height_ = 1.0f;
};

} // namespace render
