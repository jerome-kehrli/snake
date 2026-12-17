// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/render/shaders.h/.cpp (static checks of the embedded GLSL sources).

#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "render/shaders.h"

namespace sh = render::shaders;

// Visual C++ refuses a string literal longer than 16380 bytes (error C2026):
// the long GLSL sources are made of several raw literals, joined by the
// compiler. Checked on the source file itself, since GCC and Clang accept
// them whatever their length.
TEST(ShaderSources, NoStringLiteralIsTooLongForVisualCpp)
{
    std::ifstream in(SNAKE_SOURCE_ROOT "/src/render/shaders.cpp", std::ios::binary);
    if (!in) GTEST_SKIP() << "the sources are not at hand";
    const std::string src((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string open = "R\"GLSL(", close = ")GLSL\"";
    size_t at = 0;
    int literals = 0;
    while ((at = src.find(open, at)) != std::string::npos) {
        const size_t begin = at + open.size();
        const size_t end = src.find(close, begin);
        ASSERT_NE(end, std::string::npos);
        EXPECT_LE(end - begin, 16000u) << "a raw literal starting at byte " << at;
        ++literals;
        at = end + close.size();
    }
    EXPECT_GT(literals, 10);
}

namespace {

struct Program
{
    const char* name;
    std::string vertex;
    std::string fragment;
};

// The programs the game links (see Renderer::init and PostProcess::init).
std::vector<Program> programs()
{
    return {
        { "lit", sh::kLitVertex, sh::kLitFragment() },
        { "grass", sh::kGrassVertex(), sh::kGrassFragment() },
        { "precipitation", sh::kParticleVertex, sh::kPrecipFragment },
        { "shadow", sh::kShadowVertex, sh::kShadowFragment },
        { "sky", sh::kSkyVertex, sh::kSkyFragment() },
        { "overlay", sh::kOverlayVertex, sh::kOverlayFragment },
        { "particles", sh::kParticleVertex, sh::kParticleFragment },
        { "hud", sh::kHudVertex, sh::kHudFragment },
        { "bloom down", sh::kPostVertex, sh::kDownsampleFragment },
        { "bloom up", sh::kPostVertex, sh::kUpsampleFragment },
        { "composite", sh::kPostVertex, sh::kCompositeFragment },
        { "water", sh::kWaterFxVertex, sh::kWaterFxFragment },
        { "lit + water", sh::kLitVertexFx(sh::kFxWater), sh::kLitFragment(sh::kFxWater) },
        { "lit + fog", sh::kLitVertexFx(sh::kFxFog), sh::kLitFragment(sh::kFxFog) },
        { "lit + water + fog", sh::kLitVertexFx(sh::kFxWater | sh::kFxFog), sh::kLitFragment(sh::kFxWater | sh::kFxFog) },
        { "grass + fog", sh::kGrassVertex(sh::kFxFog), sh::kGrassFragment() },
    };
}

std::vector<std::pair<std::string, std::string>> allSources()
{
    std::vector<std::pair<std::string, std::string>> out;
    for (const Program& p : programs()) {
        out.emplace_back(std::string(p.name) + " vertex", p.vertex);
        out.emplace_back(std::string(p.name) + " fragment", p.fragment);
    }
    return out;
}

// The source without its comments.
std::string stripComments(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s.compare(i, 2, "//") == 0) {
            while (i < s.size() && s[i] != '\n') ++i;
            if (i < s.size()) out += '\n';
        } else if (s.compare(i, 2, "/*") == 0) {
            const size_t end = s.find("*/", i + 2);
            i = end == std::string::npos ? s.size() : end + 1;
        } else {
            out += s[i];
        }
    }
    return out;
}

size_t occurrences(const std::string& s, const std::string& what)
{
    size_t n = 0;
    for (size_t p = s.find(what); p != std::string::npos; p = s.find(what, p + 1)) ++n;
    return n;
}

// Declarations "<qualifier> <type> <name>[...];" -> (type, how many times) by name.
std::map<std::string, std::pair<std::string, int>> declarations(const std::string& source, const char* qualifier)
{
    std::map<std::string, std::pair<std::string, int>> out;
    const std::string code = stripComments(source);
    const std::regex re(std::string("(^|\\n)\\s*") + qualifier + "\\s+(\\w+)\\s+(\\w+)\\s*(\\[[^\\]]*\\])?\\s*;");
    for (auto it = std::sregex_iterator(code.begin(), code.end(), re); it != std::sregex_iterator(); ++it) {
        auto& d = out[(*it)[3].str()];
        d.first = (*it)[2].str();
        ++d.second;
    }
    return out;
}

// Declarations -> type by name.
std::map<std::string, std::string> declared(const std::string& source, const char* qualifier)
{
    std::map<std::string, std::string> out;
    for (const auto& d : declarations(source, qualifier)) out[d.first] = d.second.first;
    return out;
}

size_t declarationCount(const std::string& source, const std::string& qualifier, const std::string& name)
{
    const std::string code = stripComments(source);
    const std::regex re("(^|\\n)\\s*" + qualifier + "\\s+\\w+\\s+" + name + "\\s*(\\[[^\\]]*\\])?\\s*;");
    return static_cast<size_t>(std::distance(std::sregex_iterator(code.begin(), code.end(), re), std::sregex_iterator()));
}

bool declaresUniform(const std::string& source, const std::string& name)
{
    return declarationCount(source, "uniform", name) > 0;
}

} // namespace

TEST(Shaders, EverySourceStartsWithTheVersionLine)
{
    for (const auto& s : allSources()) {
        EXPECT_EQ(s.second.rfind("#version 330 core\n", 0), 0u) << s.first;
        EXPECT_EQ(occurrences(s.second, "#version"), 1u) << s.first;
    }
}

TEST(Shaders, EverySourceHasExactlyOneMain)
{
    for (const auto& s : allSources())
        EXPECT_EQ(occurrences(stripComments(s.second), "void main()"), 1u) << s.first;
}

TEST(Shaders, BracesParenthesesAndBracketsAreBalanced)
{
    for (const auto& s : allSources()) {
        const std::string code = stripComments(s.second);
        int braces = 0, parens = 0, brackets = 0;
        bool neverNegative = true;
        for (char c : code) {
            braces += c == '{' ? 1 : c == '}' ? -1 : 0;
            parens += c == '(' ? 1 : c == ')' ? -1 : 0;
            brackets += c == '[' ? 1 : c == ']' ? -1 : 0;
            neverNegative = neverNegative && braces >= 0 && parens >= 0 && brackets >= 0;
        }
        EXPECT_EQ(braces, 0) << s.first;
        EXPECT_EQ(parens, 0) << s.first;
        EXPECT_EQ(brackets, 0) << s.first;
        EXPECT_TRUE(neverNegative) << s.first;
    }
}

TEST(Shaders, NoNonAsciiCharacters)
{
    // Some drivers reject anything else, even in comments.
    for (const auto& s : allSources())
        for (char c : s.second) {
            const unsigned char u = static_cast<unsigned char>(c);
            EXPECT_TRUE(u == '\n' || u == '\t' || (u >= 32 && u < 127)) << s.first << " has byte " << static_cast<int>(u);
            if (!(u == '\n' || u == '\t' || (u >= 32 && u < 127))) break;
        }
}

TEST(Shaders, VertexShadersWriteGlPosition)
{
    for (const Program& p : programs())
        EXPECT_NE(stripComments(p.vertex).find("gl_Position"), std::string::npos) << p.name;
}

TEST(Shaders, FragmentShadersHaveOneColourOutput)
{
    for (const Program& p : programs()) {
        const std::map<std::string, std::string> outs = declared(p.fragment, "out");
        // The shadow pass writes depth only.
        if (std::string(p.name) == "shadow") {
            EXPECT_LE(outs.size(), 1u) << p.name;
            continue;
        }
        ASSERT_EQ(outs.size(), 1u) << p.name;
        EXPECT_EQ(outs.begin()->second, "vec4") << p.name;
    }
}

TEST(Shaders, VertexInputsUseTheBoundAttributeNames)
{
    // Shader::build binds these names to the fixed slots of mesh.h.
    const std::set<std::string> attributes = { "aPosition", "aNormal", "aUV", "aTangent", "aColor", "aBlade", "aBlade2" };
    for (const Program& p : programs())
        for (const auto& in : declared(p.vertex, "in"))
            EXPECT_TRUE(attributes.count(in.first)) << p.name << ": " << in.first;
}

TEST(Shaders, FragmentInputsMatchVertexOutputs)
{
    for (const Program& p : programs()) {
        const std::map<std::string, std::string> outs = declared(p.vertex, "out");
        for (const auto& in : declared(p.fragment, "in")) {
            const auto it = outs.find(in.first);
            ASSERT_NE(it, outs.end()) << p.name << ": " << in.first << " is not written by the vertex shader";
            EXPECT_EQ(it->second, in.second) << p.name << ": " << in.first;
        }
    }
}

TEST(Shaders, NoUniformDeclaredTwiceInOneSource)
{
    for (const auto& s : allSources())
        for (const auto& u : declarations(s.second, "uniform"))
            EXPECT_EQ(u.second.second, 1) << s.first << ": " << u.first;
}

TEST(Shaders, UniformsSharedByBothStagesHaveTheSameType)
{
    for (const Program& p : programs()) {
        const std::map<std::string, std::string> vs = declared(p.vertex, "uniform");
        for (const auto& u : declared(p.fragment, "uniform")) {
            const auto it = vs.find(u.first);
            if (it != vs.end()) {
                EXPECT_EQ(it->second, u.second) << p.name << ": " << u.first;
            }
        }
    }
}

TEST(Shaders, PostProcessUniformsExist)
{
    // The names PostProcess::finish sets.
    for (const char* n : { "uSrc", "uThreshold", "uFirst", "uTexel" })
        EXPECT_TRUE(declaresUniform(sh::kDownsampleFragment, n)) << n;
    for (const char* n : { "uSrc", "uTexel" })
        EXPECT_TRUE(declaresUniform(sh::kUpsampleFragment, n)) << n;
    for (const char* n : { "uScene", "uDepth", "uBloom", "uTexel", "uBloomStrength", "uDof", "uFocus", "uDofRange",
                           "uDofSharp", "uMaxBlur", "uNear", "uFar", "uVignette", "uAO", "uProjScale", "uHeat", "uTime",
                           "uGradeTint", "uGradeSat", "uGradeContrast", "uSunScreen", "uLensRain", "uLensSnow" })
        EXPECT_TRUE(declaresUniform(sh::kCompositeFragment, n)) << n;
}

TEST(Shaders, ParticleHudAndPrecipitationUniformsExist)
{
    for (const char* n : { "uViewProj", "uPointScale" })
        EXPECT_TRUE(declaresUniform(sh::kParticleVertex, n)) << n;
    EXPECT_TRUE(declaresUniform(sh::kPrecipFragment, "uPoints"));
    EXPECT_TRUE(declaresUniform(sh::kHudVertex, "uScreen"));
}

TEST(Shaders, LitProgramDeclaresTheCommonUniforms)
{
    const std::string vs = sh::kLitVertex;
    const std::string fs = sh::kLitFragment();
    for (const char* n : { "uModel", "uNormalMat", "uViewProj", "uClipBox", "uSway", "uTime" })
        EXPECT_TRUE(declaresUniform(vs, n)) << n;
    for (const char* n : { "uCameraPos", "uSunDir", "uSunColor", "uLampPos", "uLampOn", "uWade" })
        EXPECT_TRUE(declaresUniform(fs, n)) << n;
}

TEST(Shaders, ComposedSourcesAreBuiltOnceAndStable)
{
    // The composed sources are cached: the same pointer every call.
    EXPECT_EQ(sh::kLitFragment(), sh::kLitFragment());
    EXPECT_EQ(sh::kSkyFragment(), sh::kSkyFragment());
    EXPECT_EQ(sh::kGrassVertex(), sh::kGrassVertex());
    EXPECT_EQ(sh::kGrassFragment(), sh::kGrassFragment());
    // ... and they include the shared code.
    for (const char* src : { sh::kLitFragment(), sh::kSkyFragment(), sh::kGrassVertex(), sh::kGrassFragment() })
        EXPECT_TRUE(declaresUniform(src, "uCameraPos"));
}

TEST(Shaders, WeatherEffectVariantsHaveTheirDefinesAndTheBaseNone)
{
    const std::string base = sh::kLitFragment();
    EXPECT_EQ(base.find("#define FX_"), std::string::npos);
    EXPECT_EQ(sh::kLitFragment(0), sh::kLitFragment());
    EXPECT_EQ(sh::kLitVertexFx(0), sh::kLitVertex);
    EXPECT_EQ(sh::kGrassVertex(0), sh::kGrassVertex());
    const std::string water = sh::kLitFragment(sh::kFxWater);
    EXPECT_NE(water.find("#define FX_WATER"), std::string::npos);
    EXPECT_EQ(water.find("#define FX_FOG"), std::string::npos);
    const std::string both = sh::kLitFragment(sh::kFxWater | sh::kFxFog);
    EXPECT_NE(both.find("#define FX_WATER"), std::string::npos);
    EXPECT_NE(both.find("#define FX_FOG_PIXEL"), std::string::npos);
    EXPECT_EQ(both.rfind("#version 330 core", 0), 0u);   // (the version first)
    const std::string fogVertex = sh::kLitVertexFx(sh::kFxFog);
    EXPECT_EQ(fogVertex.rfind("#version 330 core\n#define FX_FOG", 0), 0u);
    EXPECT_TRUE(declaresUniform(fogVertex.c_str(), "uFogBank"));
    EXPECT_TRUE(declaresUniform(sh::kGrassVertex(sh::kFxFog), "uFogBankMap"));
    EXPECT_TRUE(declaresUniform(sh::kLitFragment(), "uFrostMap"));
    EXPECT_TRUE(declaresUniform(sh::kWaterFxFragment, "uMode"));
    EXPECT_TRUE(declaresUniform(sh::kWaterFxVertex, "uPointScale"));
}

TEST(Shaders, MaterialIdentifiersAreDistinctAndConsecutive)
{
    const int ids[] = { sh::kMatPlain, sh::kMatSkin, sh::kMatHead, sh::kMatEye, sh::kMatApple, sh::kMatLeaf,
                        sh::kMatStem, sh::kMatGround, sh::kMatStone, sh::kMatRock, sh::kMatGold, sh::kMatShedSkin,
                        sh::kMatFur, sh::kMatFoliage, sh::kMatBark, sh::kMatScorched, sh::kMatCliff, sh::kMatRawRock,
                        sh::kMatMushroom, sh::kMatSnow, sh::kMatFarm };
    for (int i = 0; i < static_cast<int>(sizeof(ids) / sizeof(ids[0])); ++i) EXPECT_EQ(ids[i], i);
}
