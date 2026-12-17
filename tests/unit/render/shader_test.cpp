// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/shader.h/.cpp (compiling, linking, uniforms), against the fake OpenGL.

#include <gtest/gtest.h>

#include <initializer_list>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <glm/glm.hpp>

#include "fake_gl.h"
#include "render/shader.h"

using render::Shader;

namespace {

const char* const kVs = "#version 330 core\nvoid main() { gl_Position = vec4(0.0); }\n";
const char* const kFs = "#version 330 core\nout vec4 c;\nvoid main() { c = vec4(1.0); }\n";

std::vector<float> values(std::initializer_list<float> v) { return std::vector<float>(v); }

} // namespace

TEST(Shader, BuildCompilesAVertexAndAFragmentShader)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    ASSERT_EQ(gl.sources.size(), 2u);
    EXPECT_EQ(gl.sources[0].type, static_cast<unsigned>(GL_VERTEX_SHADER));
    EXPECT_EQ(gl.sources[0].source, kVs);
    EXPECT_EQ(gl.sources[1].type, static_cast<unsigned>(GL_FRAGMENT_SHADER));
    EXPECT_EQ(gl.sources[1].source, kFs);
    EXPECT_EQ(gl.count("glCompileShader"), 2);
}

TEST(Shader, BuildLinksOneProgramWithBothShaders)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    EXPECT_EQ(gl.created("programs"), 1);
    EXPECT_EQ(gl.live("programs"), 1);
    EXPECT_EQ(gl.count("glAttachShader"), 2);
    EXPECT_EQ(gl.count("glLinkProgram"), 1);
}

TEST(Shader, BuildBindsTheSevenFixedAttributeSlotsBeforeLinking)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    EXPECT_EQ(gl.count("glBindAttribLocation"), 7);
    // The slots are bound before the link (they only apply at link time).
    size_t lastBind = 0, link = 0;
    for (size_t i = 0; i < gl.calls.size(); ++i) {
        if (gl.calls[i] == "glBindAttribLocation") lastBind = i;
        if (gl.calls[i] == "glLinkProgram") link = i;
    }
    EXPECT_LT(lastBind, link);
}

TEST(Shader, BuildDeletesTheShadersOnceLinked)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    EXPECT_EQ(gl.created("shaders"), 2);
    EXPECT_EQ(gl.deleted("shaders"), 2);
    EXPECT_EQ(gl.live("shaders"), 0);
}

TEST(Shader, CompileFailureThrowsWithTheLogAndTheName)
{
    FakeGl gl;
    gl.failCompile = true;
    gl.errorLog = "0:7(3): error: syntax error, unexpected '}'";
    Shader s;
    try {
        s.build("my program", kVs, kFs);
        FAIL() << "build should throw";
    } catch (const std::runtime_error& e) {
        const std::string what = e.what();
        EXPECT_NE(what.find("my program"), std::string::npos) << what;
        EXPECT_NE(what.find("vertex"), std::string::npos) << what;
        EXPECT_NE(what.find(gl.errorLog), std::string::npos) << what;
    }
}

TEST(Shader, CompileFailureLeaksNothingAndCreatesNoProgram)
{
    FakeGl gl;
    gl.failCompile = true;
    {
        Shader s;
        EXPECT_THROW(s.build("test", kVs, kFs), std::runtime_error);
        EXPECT_EQ(gl.created("programs"), 0);
        EXPECT_EQ(gl.live("shaders"), 0);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

// Only the fragment shader fails: the vertex one is freed all the same.
TEST(Shader, FragmentCompileFailureFreesTheVertexShader)
{
    FakeGl gl;
    gl.failCompile = true;
    gl.failCompileType = GL_FRAGMENT_SHADER;
    {
        Shader s;
        try {
            s.build("test", kVs, kFs);
            FAIL() << "build should throw";
        } catch (const std::runtime_error& e) {
            EXPECT_NE(std::string(e.what()).find("fragment"), std::string::npos) << e.what();
        }
        EXPECT_EQ(gl.created("shaders"), 2);
        EXPECT_EQ(gl.live("shaders"), 0);
        EXPECT_EQ(gl.created("programs"), 0);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

// Building again frees the first program.
TEST(Shader, BuildingAgainReplacesTheProgram)
{
    FakeGl gl;
    {
        Shader s;
        s.build("first", kVs, kFs);
        s.set("uA", 1.0f);
        s.build("second", kVs, kFs);
        EXPECT_EQ(gl.created("programs"), 2);
        EXPECT_EQ(gl.live("programs"), 1);
        // The cached locations belonged to the old program: asked again.
        const int asked = gl.count("glGetUniformLocation");
        s.set("uA", 2.0f);
        EXPECT_EQ(gl.count("glGetUniformLocation"), asked + 1);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Shader, LinkFailureThrowsWithTheLogAndTheName)
{
    FakeGl gl;
    gl.failLink = true;
    gl.errorLog = "error: unresolved symbol uFoo";
    Shader s;
    try {
        s.build("linker", kVs, kFs);
        FAIL() << "build should throw";
    } catch (const std::runtime_error& e) {
        const std::string what = e.what();
        EXPECT_NE(what.find("link"), std::string::npos) << what;
        EXPECT_NE(what.find("linker"), std::string::npos) << what;
        EXPECT_NE(what.find(gl.errorLog), std::string::npos) << what;
    }
}

TEST(Shader, LinkFailureFreesTheShadersAndTheDestructorTheProgram)
{
    FakeGl gl;
    gl.failLink = true;
    {
        Shader s;
        EXPECT_THROW(s.build("test", kVs, kFs), std::runtime_error);
        EXPECT_EQ(gl.live("shaders"), 0);
    }
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Shader, LongLogIsCarriedWhole)
{
    FakeGl gl;
    gl.failCompile = true;
    gl.errorLog = std::string(5000, 'x') + "END";
    Shader s;
    try {
        s.build("test", kVs, kFs);
        FAIL() << "build should throw";
    } catch (const std::runtime_error& e) {
        EXPECT_NE(std::string(e.what()).find(gl.errorLog), std::string::npos);
    }
}

TEST(Shader, DestructorDeletesTheProgram)
{
    FakeGl gl;
    {
        Shader s;
        s.build("test", kVs, kFs);
        EXPECT_EQ(gl.live("programs"), 1);
    }
    EXPECT_EQ(gl.deleted("programs"), 1);
    EXPECT_EQ(gl.liveTotal(), 0);
}

TEST(Shader, SwapExchangesThePrograms)
{
    FakeGl gl;
    {
        Shader a;
        Shader b;
        a.build("a", kVs, kFs);
        Shader empty;
        a.swap(empty);   // a has nothing now, `empty` the program
        gl.clear();
        a.use();
        empty.use();
        EXPECT_EQ(gl.count("glUseProgram"), 2);
        b.swap(empty);   // (b takes it; nothing is created or deleted)
        EXPECT_EQ(gl.live("programs"), 1);
    }
    EXPECT_EQ(gl.liveTotal(), 0);   // deleted once, by its last owner
}

TEST(Shader, UnbuiltShaderMakesNoCall)
{
    FakeGl gl;
    { Shader s; }
    EXPECT_TRUE(gl.calls.empty());
}

TEST(Shader, UseBindsTheProgram)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    gl.clear();
    s.use();
    EXPECT_EQ(gl.count("glUseProgram"), 1);
}

TEST(Shader, UniformLocationIsAskedOncePerName)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    s.set("uA", 1.0f);
    s.set("uA", 2.0f);
    s.set("uA", 3);
    s.set("uB", glm::vec3(1.0f));
    s.set("uB", glm::vec3(2.0f));
    EXPECT_EQ(gl.count("glGetUniformLocation"), 2);
    EXPECT_EQ(gl.uniformNamesAsked.count("uA"), 1u);
    EXPECT_EQ(gl.uniformNamesAsked.count("uB"), 1u);
    EXPECT_EQ(gl.uniforms["uA"], values({ 3.0f }));
}

TEST(Shader, LocationsAreCachedPerShader)
{
    FakeGl gl;
    Shader a, b;
    a.build("a", kVs, kFs);
    b.build("b", kVs, kFs);
    a.set("uX", 1.0f);
    b.set("uX", 1.0f);
    a.set("uX", 2.0f);
    EXPECT_EQ(gl.count("glGetUniformLocation"), 2);
}

TEST(Shader, SetIntSendsOneInteger)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    s.set("uI", -7);
    EXPECT_EQ(gl.count("glUniform1i"), 1);
    EXPECT_EQ(gl.uniforms["uI"], values({ -7.0f }));
}

TEST(Shader, SetFloatSendsOneFloat)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    s.set("uF", 0.25f);
    EXPECT_EQ(gl.count("glUniform1f"), 1);
    EXPECT_EQ(gl.uniforms["uF"], values({ 0.25f }));
}

TEST(Shader, SetVectorsSendTheirComponentsInOrder)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    s.set("u2", glm::vec2(1.0f, 2.0f));
    s.set("u3", glm::vec3(3.0f, 4.0f, 5.0f));
    s.set("u4", glm::vec4(6.0f, 7.0f, 8.0f, 9.0f));
    EXPECT_EQ(gl.count("glUniform2f"), 1);
    EXPECT_EQ(gl.count("glUniform3f"), 1);
    EXPECT_EQ(gl.count("glUniform4f"), 1);
    EXPECT_EQ(gl.uniforms["u2"], values({ 1.0f, 2.0f }));
    EXPECT_EQ(gl.uniforms["u3"], values({ 3.0f, 4.0f, 5.0f }));
    EXPECT_EQ(gl.uniforms["u4"], values({ 6.0f, 7.0f, 8.0f, 9.0f }));
}

TEST(Shader, SetMat3SendsNineFloatsColumnMajor)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    glm::mat3 m(0.0f);
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) m[c][r] = static_cast<float>(c * 3 + r);
    s.set("uM3", m);
    EXPECT_EQ(gl.count("glUniformMatrix3fv"), 1);
    const std::vector<float>& v = gl.uniforms["uM3"];
    ASSERT_EQ(v.size(), 9u);
    for (int i = 0; i < 9; ++i) EXPECT_EQ(v[static_cast<size_t>(i)], static_cast<float>(i));
}

TEST(Shader, SetMat4SendsSixteenFloatsColumnMajor)
{
    FakeGl gl;
    Shader s;
    s.build("test", kVs, kFs);
    glm::mat4 m(0.0f);
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) m[c][r] = static_cast<float>(c * 4 + r);
    s.set("uM4", m);
    EXPECT_EQ(gl.count("glUniformMatrix4fv"), 1);
    const std::vector<float>& v = gl.uniforms["uM4"];
    ASSERT_EQ(v.size(), 16u);
    for (int i = 0; i < 16; ++i) EXPECT_EQ(v[static_cast<size_t>(i)], static_cast<float>(i));
}

TEST(Shader, NotCopyable)
{
    static_assert(!std::is_copy_constructible<Shader>::value, "a Shader owns a GL program");
    static_assert(!std::is_copy_assignable<Shader>::value, "a Shader owns a GL program");
    SUCCEED();
}
