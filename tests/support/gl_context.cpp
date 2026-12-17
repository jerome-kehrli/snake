// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "gl_context.h"

#include <cstdlib>
#include <cstring>
#include <memory>

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#if defined(__linux__)
#include <dlfcn.h>
#endif

namespace {

std::string g_why = "not tried";

bool loadEntryPoints(gl::ProcLoader loader, std::string& why)
{
    const char* missing = nullptr;
    if (!gl::load(loader, &missing)) {
        why = std::string("entry point missing: ") + (missing ? missing : "?");
        return false;
    }
    return true;
}

// --- EGL (Linux, headless) ---------------------------------------------------
#if defined(__linux__)
// The few EGL definitions needed, so that no EGL headers are required.
using EGLDisplay = void*;
using EGLConfig = void*;
using EGLContext = void*;
using EGLSurface = void*;
using EGLint = int32_t;
using EGLBoolean = unsigned;
using EGLenum = unsigned;
constexpr EGLint kNone = 0x3038, kSurfaceType = 0x3033, kPbufferBit = 0x0001,
                 kRenderableType = 0x3040, kOpenGLBit = 0x0008, kWidth = 0x3057, kHeight = 0x3056,
                 kMajor = 0x3098, kMinor = 0x30FB, kProfileMask = 0x30FD, kCoreBit = 0x0001;
constexpr EGLenum kOpenGLApi = 0x30A2, kPlatformSurfaceless = 0x31DD;

struct Egl
{
    void* lib = nullptr;
    void* (*getProcAddress)(const char*) = nullptr;
    EGLDisplay (*getDisplay)(void*) = nullptr;
    EGLDisplay (*getPlatformDisplay)(EGLenum, void*, const intptr_t*) = nullptr;
    EGLBoolean (*initialize)(EGLDisplay, EGLint*, EGLint*) = nullptr;
    EGLBoolean (*bindApi)(EGLenum) = nullptr;
    EGLBoolean (*chooseConfig)(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*) = nullptr;
    EGLContext (*createContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint*) = nullptr;
    EGLSurface (*createPbuffer)(EGLDisplay, EGLConfig, const EGLint*) = nullptr;
    EGLBoolean (*makeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext) = nullptr;
};
Egl g_egl;

gl::GenericProc eglLoader(const char* name)
{
    return reinterpret_cast<gl::GenericProc>(g_egl.getProcAddress(name));
}

class EglContext : public GlContext
{
public:
    static std::unique_ptr<GlContext> make(std::string& why)
    {
        Egl& e = g_egl;
        e.lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!e.lib) { why = "libEGL.so.1 not found"; return nullptr; }
        auto sym = [&](auto& f, const char* n) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(e.lib, n)); return f != nullptr; };
        if (!sym(e.getProcAddress, "eglGetProcAddress") || !sym(e.getDisplay, "eglGetDisplay") || !sym(e.initialize, "eglInitialize")
            || !sym(e.bindApi, "eglBindAPI") || !sym(e.chooseConfig, "eglChooseConfig") || !sym(e.createContext, "eglCreateContext")
            || !sym(e.createPbuffer, "eglCreatePbufferSurface") || !sym(e.makeCurrent, "eglMakeCurrent")) {
            why = "libEGL lacks a function";
            return nullptr;
        }
        e.getPlatformDisplay = reinterpret_cast<decltype(e.getPlatformDisplay)>(e.getProcAddress("eglGetPlatformDisplayEXT"));

        // Headless first (no display needed), then the default display.
        std::vector<EGLDisplay> displays;
        if (e.getPlatformDisplay) displays.push_back(e.getPlatformDisplay(kPlatformSurfaceless, nullptr, nullptr));
        displays.push_back(e.getDisplay(nullptr));
        for (EGLDisplay dpy : displays) {
            EGLint major = 0, minor = 0;
            if (!dpy || !e.initialize(dpy, &major, &minor) || !e.bindApi(kOpenGLApi)) continue;
            const EGLint configAttribs[] = { kRenderableType, kOpenGLBit, kNone };
            EGLConfig config = nullptr;
            EGLint n = 0;
            // Headless software rendering may offer no config at all: then a
            // context without one (EGL_KHR_no_config_context, config null).
            if (!e.chooseConfig(dpy, configAttribs, &config, 1, &n) || n < 1) config = nullptr;
            const EGLint ctxAttribs[] = { kMajor, 3, kMinor, 3, kProfileMask, kCoreBit, kNone };
            EGLContext ctx = e.createContext(dpy, config, nullptr, ctxAttribs);
            if (!ctx) continue;
            // The tests render into their own framebuffers: no surface needed.
            if (!e.makeCurrent(dpy, nullptr, nullptr, ctx)) {
                const EGLint pbAttribs[] = { kSurfaceType, kPbufferBit, kRenderableType, kOpenGLBit, kNone };
                EGLConfig pbConfig = nullptr;
                if (!e.chooseConfig(dpy, pbAttribs, &pbConfig, 1, &n) || n < 1) continue;
                const EGLint size[] = { kWidth, 16, kHeight, 16, kNone };
                EGLSurface surface = e.createPbuffer(dpy, pbConfig, size);
                if (!surface || !e.makeCurrent(dpy, surface, surface, ctx)) continue;
            }
            if (!loadEntryPoints(&eglLoader, why)) return nullptr;
            auto c = std::make_unique<EglContext>();
            c->description_ = std::string("EGL: ") + reinterpret_cast<const char*>(glGetString(GL_RENDERER));
            return c;
        }
        why = "EGL: no display gave an OpenGL 3.3 core context";
        return nullptr;
    }
};
#endif

// --- GLFW hidden window ------------------------------------------------------
gl::GenericProc glfwLoader(const char* name)
{
    return reinterpret_cast<gl::GenericProc>(glfwGetProcAddress(name));
}

class GlfwContext : public GlContext
{
public:
    ~GlfwContext() override
    {
        if (window_) glfwDestroyWindow(window_);
        glfwTerminate();
    }

    static std::unique_ptr<GlContext> make(std::string& why)
    {
        if (!glfwInit()) {
            why = "GLFW: no display";
            return nullptr;
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
        GLFWwindow* w = glfwCreateWindow(64, 64, "snake tests", nullptr, nullptr);
        if (!w) {
            why = "GLFW: no OpenGL 3.3 core context";
            glfwTerminate();
            return nullptr;
        }
        glfwMakeContextCurrent(w);
        auto c = std::make_unique<GlfwContext>();
        c->window_ = w;
        if (!loadEntryPoints(&glfwLoader, why)) return nullptr;
        c->description_ = std::string("GLFW: ") + reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        return c;
    }

private:
    GLFWwindow* window_ = nullptr;
};

std::unique_ptr<GlContext> makeContext()
{
    const char* env = std::getenv("SNAKE_TEST_GL");
    const std::string want = env ? env : "";
    if (want == "none") {
        g_why = "SNAKE_TEST_GL=none";
        return nullptr;
    }
    std::string why;
#if defined(__linux__)
    if (want != "glfw") {
        if (auto c = EglContext::make(why)) return c;
        g_why = why;
        if (want == "egl") return nullptr;
    }
#endif
    if (auto c = GlfwContext::make(why)) return c;
    g_why = g_why == "not tried" ? why : g_why + "; " + why;
    return nullptr;
}

} // namespace

GlContext* GlContext::get()
{
    static std::unique_ptr<GlContext> context = [] {
        auto c = makeContext();
        if (c) std::printf("[ GL       ] %s\n", c->description().c_str());
        return c;
    }();
    return context.get();
}

const std::string& GlContext::whyNot()
{
    return g_why;
}

Target::Target(int width, int height)
    : w_(width), h_(height)
{
    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glGenTextures(1, &color_);
    glBindTexture(GL_TEXTURE_2D, color_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_, 0);
    glGenRenderbuffers(1, &depth_);
    glBindRenderbuffer(GL_RENDERBUFFER, depth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
    complete_ = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

Target::~Target()
{
    glDeleteFramebuffers(1, &fbo_);
    glDeleteTextures(1, &color_);
    glDeleteRenderbuffers(1, &depth_);
}

std::vector<unsigned char> Target::read() const
{
    std::vector<unsigned char> pixels(static_cast<size_t>(w_) * h_ * 3);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w_, h_, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return pixels;
}

std::vector<GLenum> glErrors()
{
    std::vector<GLenum> errors;
    for (int i = 0; i < 32; ++i) {
        const GLenum e = glGetError();
        if (e == 0) break;
        errors.push_back(e);
    }
    return errors;
}
