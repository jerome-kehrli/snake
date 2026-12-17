// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// The renderer: water running off the levels, hail, spindrift, growing
// frost and fog banks (see WeatherFx).

#include "render/renderer.h"

#include <algorithm>
#include <cmath>

#include "render/renderer_internal.h"
#include "render/shaders.h"

namespace render {

void Renderer::updateWeatherFx(float dt)
{
    // The snake's body, for the hail to bounce on.
    std::vector<WeatherFx::Obstacle> body;
    if (weather_.hail() > 0.0f || !weatherFx_.pellets().empty()) {
        for (int k = 0; k < lookCount_; ++k) {
            const Look& l = looks_[k];
            const float len = l.path.length();
            for (float s = 0.0f; s < len; s += 0.3f)
                body.push_back({ l.path.point(s), std::max(0.05f, bodyRadius(l.path, l.style, s)) });
        }
    }
    weatherFx_.setObstacles(body);

    WeatherFx::Conditions c;
    c.rain = weather_.rain();
    c.heavy = weather_.heavyRain();
    c.hail = weather_.hail();
    c.snow = weather_.snow();
    c.snowCover = weather_.snowCover();
    c.clouds = weather_.clouds();
    c.season = season_;
    c.daylight = clock_.daylight();
    c.sunElevation = clock_.sunElevation();
    c.hour = clock_.hour();
    c.sunrise = clock_.sunrise();
    c.windDir = wind_.direction();
    c.wind = wind_.strength();
    weatherFx_.update(dt, c);
}

void Renderer::buildShaderVariants()
{
    litVariant_ = 0;
    grassVariant_ = 0;
    for (int fx = 1; fx < 4; ++fx) litPool_[fx].build("lit+fx", shaders::kLitVertexFx(fx), shaders::kLitFragment(fx));
    // The pattern of the fog banks.
    const int size = 128;
    const std::vector<unsigned char> pattern = WeatherFx::fogBankPattern(size);
    glGenTextures(1, &fogBankTex_);
    glBindTexture(GL_TEXTURE_2D, fogBankTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, size, size, 0, GL_RED, GL_UNSIGNED_BYTE, pattern.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    // The frost crystals, with their smaller copies (box filtered).
    {
        int s = 512;
        std::vector<unsigned char> level = WeatherFx::frostPattern(s);
        glGenTextures(1, &frostTex_);
        glBindTexture(GL_TEXTURE_2D, frostTex_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (int lod = 0;; ++lod) {
            glTexImage2D(GL_TEXTURE_2D, lod, GL_RGBA8, s, s, 0, GL_RGBA, GL_UNSIGNED_BYTE, level.data());
            if (s == 1) break;
            const int n = s / 2;
            std::vector<unsigned char> next(static_cast<size_t>(n * n * 4));
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                    for (int c = 0; c < 4; ++c) {
                        auto at = [&](int dx, int dy) {
                            return static_cast<int>(level[static_cast<size_t>(((2 * y + dy) * s + 2 * x + dx) * 4 + c)]);
                        };
                        next[static_cast<size_t>((y * n + x) * 4 + c)] =
                            static_cast<unsigned char>((at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1) + 2) / 4);
                    }
            level.swap(next);
            s = n;
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    grassPool_[1].build("grass+fog", shaders::kGrassVertex(shaders::kFxFog), shaders::kGrassFragment());
}

void Renderer::selectShaderVariants()
{
    // The costly parts only while they show: the rain rings and the ice (in
    // the rain, or with frozen water about), the frost, the fog banks.
    const bool water = weather_.rain() > 0.02f || weatherFx_.frost() > 0.0f || (ice_ > 0.01f && waterAbout_);
    const bool fog = weatherFx_.fogDensity() > 0.0f;
    const int lit = (water ? shaders::kFxWater : 0) | (fog ? shaders::kFxFog : 0);
    if (lit != litVariant_) {
        lit_.swap(litPool_[litVariant_]);
        lit_.swap(litPool_[lit]);
        litVariant_ = lit;
    }
    const int grass = fog ? 1 : 0;
    if (grass != grassVariant_) {
        grassShader_.swap(grassPool_[grassVariant_]);
        grassShader_.swap(grassPool_[grass]);
        grassVariant_ = grass;
    }
}

glm::vec3 Renderer::displayedWhite() const
{
    // The light falling on it (sun, sky, fill), then the tone mapping of the
    // lit shader (ACES, then gamma).
    const glm::vec3 light = skyColor_ + lightColor_ * (0.25f + 0.35f * std::max(lightDir_.z, 0.0f)) + fillColor_ * 0.5f;
    glm::vec3 out;
    for (int i = 0; i < 3; ++i) {
        const float x = light[i] * 0.9f;
        const float c = std::clamp((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f), 0.0f, 1.0f);
        out[i] = std::pow(c, 1.0f / 2.2f);
    }
    return out;
}

} // namespace render
