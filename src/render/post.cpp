// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "render/post.h"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "render/shaders.h"

namespace render {

namespace {

GLuint makeTexture(GLint internalFormat, int w, int h, GLenum format, GLenum type, GLint filter)
{
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, w, h, 0, format, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

void checkComplete(const char* what)
{
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error(std::string("The ") + what + " framebuffer is not supported by this GPU.");
}

float halton(unsigned i, unsigned base)
{
    float f = 1.0f, r = 0.0f;
    while (i > 0) {
        f /= static_cast<float>(base);
        r += f * static_cast<float>(i % base);
        i /= base;
    }
    return r;
}

} // namespace

glm::vec2 taaJitter(unsigned frame)
{
    const unsigned i = frame % 8u + 1u;
    return glm::vec2(halton(i, 2u), halton(i, 3u)) - 0.5f;
}

PostProcess::~PostProcess()
{
    release();
    if (blackTex_) glDeleteTextures(1, &blackTex_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void PostProcess::init()
{
    down_.build("bloom down", shaders::kPostVertex, shaders::kDownsampleFragment);
    up_.build("bloom up", shaders::kPostVertex, shaders::kUpsampleFragment);
    composite_.build("composite", shaders::kPostVertex, shaders::kCompositeFragment);
    taa_.build("temporal anti-aliasing", shaders::kPostVertex, shaders::kTaaFragment);
    glGenVertexArrays(1, &vao_);

    const unsigned char black[4] = { 0, 0, 0, 255 };
    glGenTextures(1, &blackTex_);
    glBindTexture(GL_TEXTURE_2D, blackTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void PostProcess::release()
{
    for (Level& l : levels_) {
        glDeleteFramebuffers(1, &l.fbo);
        glDeleteTextures(1, &l.tex);
    }
    levels_.clear();
    if (msFbo_) glDeleteFramebuffers(1, &msFbo_);
    if (msColor_) glDeleteRenderbuffers(1, &msColor_);
    if (msDepth_) glDeleteRenderbuffers(1, &msDepth_);
    if (resolveFbo_) glDeleteFramebuffers(1, &resolveFbo_);
    if (colorTex_) glDeleteTextures(1, &colorTex_);
    if (depthTex_) glDeleteTextures(1, &depthTex_);
    msFbo_ = msColor_ = msDepth_ = resolveFbo_ = colorTex_ = depthTex_ = 0;
    releaseHistory();
    width_ = height_ = 0;
}

GLuint PostProcess::begin(int width, int height)
{
    if (width == width_ && height == height_ && msFbo_) return msFbo_;
    release();

    // Multisampled scene.
    glGenFramebuffers(1, &msFbo_);
    glGenRenderbuffers(1, &msColor_);
    glGenRenderbuffers(1, &msDepth_);
    glBindFramebuffer(GL_FRAMEBUFFER, msFbo_);
    glBindRenderbuffer(GL_RENDERBUFFER, msColor_);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msColor_);
    glBindRenderbuffer(GL_RENDERBUFFER, msDepth_);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msDepth_);
    checkComplete("multisampled scene");

    // Resolved scene, readable by the shaders.
    colorTex_ = makeTexture(GL_RGBA8, width, height, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    depthTex_ = makeTexture(GL_DEPTH_COMPONENT24, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, GL_NEAREST);
    glGenFramebuffers(1, &resolveFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex_, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTex_, 0);
    checkComplete("resolve");

    // Bloom chain: half size, then halved again and again.
    int w = std::max(1, width / 2);
    int h = std::max(1, height / 2);
    for (int i = 0; i < 6 && w >= 4 && h >= 4; ++i) {
        Level l;
        l.w = w;
        l.h = h;
        l.tex = makeTexture(GL_RGBA16F, w, h, GL_RGBA, GL_HALF_FLOAT, GL_LINEAR);
        glGenFramebuffers(1, &l.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, l.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, l.tex, 0);
        checkComplete("bloom");
        levels_.push_back(l);
        w /= 2;
        h /= 2;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // Only now: if a framebuffer could not be made (exception above), the
    // next call tries again instead of returning the incomplete one.
    width_ = width;
    height_ = height;
    return msFbo_;
}

void PostProcess::releaseHistory()
{
    for (int i = 0; i < 2; ++i) {
        if (histFbo_[i]) glDeleteFramebuffers(1, &histFbo_[i]);
        if (histTex_[i]) glDeleteTextures(1, &histTex_[i]);
        histFbo_[i] = histTex_[i] = 0;
    }
    histValid_ = false;
}

GLuint PostProcess::temporal(const PostSettings& p)
{
    if (!histTex_[0]) {
        for (int i = 0; i < 2; ++i) {
            histTex_[i] = makeTexture(GL_RGBA16F, width_, height_, GL_RGBA, GL_HALF_FLOAT, GL_LINEAR);
            glGenFramebuffers(1, &histFbo_[i]);
            glBindFramebuffer(GL_FRAMEBUFFER, histFbo_[i]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, histTex_[i], 0);
            checkComplete("temporal anti-aliasing");
        }
        histValid_ = false;
    }
    const int prev = histCur_;
    histCur_ = 1 - histCur_;
    glBindFramebuffer(GL_FRAMEBUFFER, histFbo_[histCur_]);
    glViewport(0, 0, width_, height_);
    taa_.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, colorTex_);
    glActiveTexture(GL_TEXTURE0 + 1);
    glBindTexture(GL_TEXTURE_2D, histTex_[prev]);
    glActiveTexture(GL_TEXTURE0 + 2);
    glBindTexture(GL_TEXTURE_2D, depthTex_);
    glActiveTexture(GL_TEXTURE0);
    taa_.set("uCurrent", 0);
    taa_.set("uHistory", 1);
    taa_.set("uDepth", 2);
    taa_.set("uReproject", p.reproject);
    taa_.set("uTexel", glm::vec2(1.0f / static_cast<float>(width_), 1.0f / static_cast<float>(height_)));
    taa_.set("uHistoryOn", histValid_ && !p.resetTaa ? 1.0f : 0.0f);
    drawQuad();
    histValid_ = true;
    return histTex_[histCur_];
}

void PostProcess::drawQuad() const
{
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

void PostProcess::finish(GLuint target, const PostSettings& p, int x)
{
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_FALSE);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, msFbo_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
    glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (p.dof || p.ao > 0.0f || p.heat > 0.0f || p.sunScreen.z > 0.0f || p.taa)
        glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_DEPTH_BUFFER_BIT, GL_NEAREST);

    // The scene as shown: with the temporal anti-aliasing, the blend of the
    // frames; it costs nothing when off (and the history is let go).
    GLuint scene = colorTex_;
    if (p.taa) scene = temporal(p);
    else if (histTex_[0]) releaseHistory();

    const bool bloom = p.bloom > 0.0f && !levels_.empty();
    if (bloom) {
        // Down: bright parts, then smaller and smaller.
        down_.use();
        down_.set("uSrc", 0);
        down_.set("uThreshold", p.bloomThreshold);
        glActiveTexture(GL_TEXTURE0);
        for (size_t i = 0; i < levels_.size(); ++i) {
            const Level& l = levels_[i];
            const bool first = i == 0;
            const int sw = first ? width_ : levels_[i - 1].w;
            const int sh = first ? height_ : levels_[i - 1].h;
            glBindFramebuffer(GL_FRAMEBUFFER, l.fbo);
            glViewport(0, 0, l.w, l.h);
            glBindTexture(GL_TEXTURE_2D, first ? scene : levels_[i - 1].tex);
            down_.set("uFirst", first ? 1 : 0);
            down_.set("uTexel", glm::vec2(1.0f / static_cast<float>(sw), 1.0f / static_cast<float>(sh)));
            drawQuad();
        }
        // Up: each level adds its blurred copy to the bigger one.
        up_.use();
        up_.set("uSrc", 0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        for (size_t i = levels_.size() - 1; i > 0; --i) {
            const Level& src = levels_[i];
            const Level& dst = levels_[i - 1];
            glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo);
            glViewport(0, 0, dst.w, dst.h);
            glBindTexture(GL_TEXTURE_2D, src.tex);
            up_.set("uTexel", glm::vec2(1.0f / static_cast<float>(src.w), 1.0f / static_cast<float>(src.h)));
            drawQuad();
        }
        glDisable(GL_BLEND);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(x, 0, width_, height_);
    composite_.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scene);
    glActiveTexture(GL_TEXTURE0 + 1);
    glBindTexture(GL_TEXTURE_2D, depthTex_);
    glActiveTexture(GL_TEXTURE0 + 2);
    glBindTexture(GL_TEXTURE_2D, bloom ? levels_[0].tex : blackTex_);
    glActiveTexture(GL_TEXTURE0);
    composite_.set("uScene", 0);
    composite_.set("uDepth", 1);
    composite_.set("uBloom", 2);
    composite_.set("uTexel", glm::vec2(1.0f / static_cast<float>(width_), 1.0f / static_cast<float>(height_)));
    // The levels are averages: give back the energy lost in the chain.
    composite_.set("uBloomStrength", bloom ? p.bloom * 1.5f : 0.0f);
    composite_.set("uDof", p.dof ? 1 : 0);
    composite_.set("uFocus", p.focus);
    composite_.set("uDofRange", p.dofRange);
    composite_.set("uDofSharp", p.dofSharp);
    composite_.set("uMaxBlur", p.maxBlur);
    composite_.set("uNear", p.nearPlane);
    composite_.set("uFar", p.farPlane);
    composite_.set("uVignette", p.vignette);
    composite_.set("uAO", p.ao);
    composite_.set("uProjScale", p.projScale);
    composite_.set("uHeat", p.heat);
    composite_.set("uTime", p.time);
    composite_.set("uGradeTint", p.gradeTint);
    composite_.set("uGradeSat", p.gradeSat);
    composite_.set("uGradeContrast", p.gradeContrast);
    composite_.set("uSunScreen", p.sunScreen);
    composite_.set("uLensRain", p.lensRain);
    composite_.set("uLensSnow", p.lensSnow);
    composite_.set("uSharpen", p.taa ? p.sharpen : 0.0f);
    drawQuad();
    glDepthMask(GL_TRUE);
}

} // namespace render
