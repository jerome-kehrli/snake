// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <vector>

#include "render/gl.h"
#include "render/shader.h"

namespace render {

struct PostSettings
{
    float bloom = 0.0f;          // strength, 0 = off
    float bloomThreshold = 0.72f;
    bool dof = false;
    float focus = 6.0f;          // distance in focus
    float dofRange = 8.0f;       // distance behind the focus where the blur is full
    float dofSharp = 0.0f;       // around the focus, this far behind and half as far in front: sharp
    float maxBlur = 6.0f;        // pixels
    float nearPlane = 0.1f;
    float farPlane = 200.0f;
    float vignette = 0.0f;
    float ao = 0.0f;             // ambient occlusion strength
    float projScale = 600.0f;    // pixels per world unit at distance 1
    float heat = 0.0f;           // heat haze 0..1
    float time = 0.0f;
    glm::vec3 gradeTint{ 1.0f }; // colour grading
    float gradeSat = 1.0f;
    float gradeContrast = 1.0f;
    glm::vec3 sunScreen{ 0.0f }; // the sun on the screen: uv, visibility
    float lensRain = 0.0f;
    float lensSnow = 0.0f;
    // Temporal anti-aliasing: the scene was drawn with a sub-pixel shift;
    // reproject maps this frame's clip space (without the shift) to the
    // previous frame's. resetTaa: the view jumped, start again.
    bool taa = false;
    bool resetTaa = false;
    glm::mat4 reproject{ 1.0f };
    float sharpen = 0.0f;
};

// The sub-pixel shift of frame n for the temporal anti-aliasing (Halton 2, 3):
// in pixels, within [-0.5, 0.5].
glm::vec2 taaJitter(unsigned frame);

// The scene is drawn into a multisampled offscreen buffer; then bloom and
// depth of field are applied on the way to the final target.
class PostProcess
{
public:
    PostProcess() = default;
    ~PostProcess();
    PostProcess(const PostProcess&) = delete;
    PostProcess& operator=(const PostProcess&) = delete;

    void init();
    // (Re)creates the buffers when the size changes. Returns the framebuffer
    // to draw the scene into.
    GLuint begin(int width, int height);
    // Resolves the scene and draws the final image into `target`.
    // Into the target, at x (split screen: the right half).
    void finish(GLuint target, const PostSettings& settings, int x = 0);

private:
    void release();
    void drawQuad() const;
    // Blends the resolved scene with the history; returns the texture to show.
    GLuint temporal(const PostSettings& p);
    void releaseHistory();

    struct Level { GLuint fbo = 0; GLuint tex = 0; int w = 0; int h = 0; };

    Shader down_;
    Shader up_;
    Shader composite_;
    GLuint vao_ = 0;

    int width_ = 0;
    int height_ = 0;
    GLuint msFbo_ = 0, msColor_ = 0, msDepth_ = 0;
    GLuint resolveFbo_ = 0, colorTex_ = 0, depthTex_ = 0;
    std::vector<Level> levels_;
    GLuint blackTex_ = 0;
    // Temporal anti-aliasing: two history images, written in turn.
    Shader taa_;
    GLuint histTex_[2] = { 0, 0 };
    GLuint histFbo_[2] = { 0, 0 };
    int histCur_ = 0;
    bool histValid_ = false;
};

} // namespace render
