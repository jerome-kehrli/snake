// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// A fake OpenGL for unit tests: every entry point of the loader (gl.h) is a
// function that records its call, and the ones that create, delete, compile
// or draw keep enough state for the tests to check what the code did:
// objects created and deleted (leaks), shader sources, uniforms set, buffer
// sizes, draw calls, enabled capabilities.
//
//     FakeGl gl;                  // installs itself (gl::load) ...
//     render::Mesh m; m.upload(data);
//     EXPECT_EQ(gl.live("buffers"), 2);
//                                 // ... and the destructor uninstalls it
//
// This is the usual way to unit test code over a C graphics API: the calls
// go through function pointers, so a test can point them to fakes. Real
// rendering is tested separately, against a real headless context (gl/).

#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "render/gl.h"

class FakeGl
{
public:
    FakeGl();
    ~FakeGl();
    FakeGl(const FakeGl&) = delete;
    FakeGl& operator=(const FakeGl&) = delete;

    // Every call, in order ("glBindBuffer", ...).
    std::vector<std::string> calls;
    int count(const std::string& name) const;
    void clear() { calls.clear(); }

    // Objects by kind: "buffers", "textures", "vertexArrays", "framebuffers",
    // "renderbuffers", "queries", "shaders", "programs".
    int created(const std::string& kind) const;
    int deleted(const std::string& kind) const;
    int live(const std::string& kind) const;
    int liveTotal() const;

    // Shaders.
    struct ShaderSource { unsigned id; unsigned type; std::string source; };
    std::vector<ShaderSource> sources;
    bool failCompile = false;    // the next compilations fail, with this log
    unsigned failCompileType = 0;   // ... only this kind (GL_FRAGMENT_SHADER...), 0: all
    bool failLink = false;
    std::string errorLog = "0:1(1): error: fake failure";

    // Uniforms: location by name (per program), and the last values set.
    std::map<std::string, std::vector<float>> uniforms;   // by name
    std::set<std::string> uniformNamesAsked;

    // Buffers, textures, draws.
    std::vector<long long> bufferSizes;        // glBufferData sizes, in order
    struct Texture { int w, h; unsigned internalFormat; };
    std::vector<Texture> textures;             // glTexImage2D, in order
    int drawCalls = 0;                         // glDraw* calls
    long long drawnElements = 0;               // vertices or indices drawn
    long long drawnPoints = 0;                 // of which as GL_POINTS (particles, snow...)
    std::set<unsigned> enabled;                // glEnable minus glDisable
    int viewport[4] = { 0, 0, 0, 0 };
    unsigned framebufferStatus = GL_FRAMEBUFFER_COMPLETE;

    static FakeGl* current;    // the installed one (the entry points need it)

    // Bookkeeping used by the fake entry points.
    unsigned newObject(const std::string& kind);
    void dropObject(const std::string& kind, unsigned id);
    std::string uniformName(int location) const;
    int locationOf(const std::string& name);

private:
    std::map<std::string, std::set<unsigned>> live_;
    std::map<std::string, int> created_, deleted_;
    std::map<std::string, int> locations_;
    unsigned next_ = 1;
};
