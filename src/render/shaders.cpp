// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#include "render/shaders.h"

#include <string>

namespace render::shaders {

namespace {

// Visual C++ takes no string literal over 16 KB: the long sources below are
// cut into several raw literals, which the compiler joins back together.

// Shared by every lit surface: noise, lights, shadows, fog and tone mapping.
const char* const kCommon = R"GLSL(
uniform vec3 uCameraPos;
uniform vec3 uSunDir;        // towards the sun
uniform vec3 uSunColor;
uniform vec3 uFillDir;
uniform vec3 uFillColor;
uniform vec3 uSkyColor;
uniform vec3 uGroundColor;
uniform vec3 uFogColor;
uniform float uTime;
uniform float uFogStart;     // distance from the centre where the fog starts
uniform vec2 uWindDir;
uniform float uWindStrength;
uniform vec2 uWindScroll;
uniform vec2 uCloudOffset;   // drift of the clouds
uniform float uClouds;       // 0 clear sky .. 1 overcast
uniform float uWet;          // 0..1 rain on the ground
uniform float uSnowCover;    // 0..1 snow on the ground
uniform float uFogDensity;
uniform float uRain;         // 0..1 falling rain
uniform float uNight;        // 0 day .. 1 night
uniform vec4 uSeason;        // weights of spring, summer, autumn, winter
uniform float uPuddles;      // 0..1 how much water lies in the hollows
uniform float uFrost;        // 0..1 frost on clear cold nights
uniform vec3 uZenithColor;
uniform vec3 uGlowPos;       // a small light (the golden apple at night)
uniform vec3 uGlowColor;     // black: none
uniform vec2 uBoardHalf;     // half size of the board
uniform float uRainbow;      // 0..1 after the rain, in the sunshine
uniform float uTerrainTop;   // height of the highest level of the board (3D map)
uniform float uGroundMist;   // 0..1: mist lying in the low places (dawn)
// Street lamps at the corners of the board, shining down at night.
uniform vec3 uLampPos[4];
uniform float uLampOn[4];    // 0 off .. 1 on
uniform vec3 uLampColor;
uniform float uLampRange;    // how far from its foot a lamp lights the ground
uniform float uShadeFrost;   // 0..1: winter mornings, frost lingers in the shade
uniform vec4 uPond;          // the pond: centre x, y, mean radius (0: none), how far its water went down (0..1)
uniform vec4 uPondShape;     // its shore: two harmonics (amplitude, phase, amplitude, phase)
uniform float uPondIce;      // 0..1: the pond is frozen
uniform vec2 uPondReflScale; // where the pond finds its reflection: screen uv times this (1, or a smaller copy)
uniform vec2 uTownDir;       // the direction of the distant town on the horizon
uniform vec3 uTownGlow;      // the glow of its lights at night (black: none)

const float PI = 3.14159265;

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1.0, 0.0)), u.x),
               mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), u.x), u.y);
}

float fbm(vec2 p)
{
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 5; ++i) {
        v += a * noise(p);
        p = mat2(1.6, 1.2, -1.2, 1.6) * p;
        a *= 0.5;
    }
    return v;
}

vec3 srgb(vec3 c) { return pow(c, vec3(2.2)); }

// Gusts: bands of stronger wind travelling across the meadow (0..1).
float windGust(vec2 p)
{
    vec2 q = p - uWindScroll;
    float g = noise(q * 0.16) * 0.65 + noise(q * 0.45 + 7.0) * 0.35;
    return smoothstep(0.35, 0.75, g);
}

vec3 tonemap(vec3 x)
{
    // ACES filmic approximation (K. Narkowicz), then gamma.
    x *= 0.9;
    vec3 c = clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
    return pow(c, vec3(1.0 / 2.2));
}

// How much snow lies on a surface: on what faces up, first in patches.
float snowAmount(vec3 P, vec3 N)
{
    if (uSnowCover < 0.005) return 0.0;
    float n = noise(P.xy * 2.3) * 0.6 + noise(P.xy * 9.0) * 0.4;
    float up = smoothstep(0.15, 0.75, N.z);
    float c = uSnowCover * 1.3 - (1.0 - up) * 1.0 - n * 0.35;
    return smoothstep(0.0, 0.25, c);
}

const vec3 kSnow = vec3(0.86, 0.89, 0.95);
const vec3 kFrost = vec3(0.80, 0.86, 0.95);

// Puddles in the hollows of the ground after the rain (0..1): a few small
// ones, fewer still on the board.
uniform sampler2D uPuddleMap;   // the puddles of the board (the game's own), one texel per cell
// What the past games left: one texel per cell, with a ring for the walls:
// r worn grass, b moss on the walls.
uniform sampler2D uMemory;
uniform float uMemoryOn;
float wornAt(vec2 xy)
{
    if (uMemoryOn < 0.5 || abs(xy.x) > uBoardHalf.x || abs(xy.y) > uBoardHalf.y) return 0.0;
    return texture(uMemory, (xy + uBoardHalf + 1.0) / (2.0 * uBoardHalf + 2.0)).r;
}
// The height of the level at a point (0 outside the board).
float levelAt(vec2 xy)
{
    if (uMemoryOn < 0.5) return 0.0;
    ivec2 c = ivec2(floor(xy + uBoardHalf + 1.0));
    ivec2 n = ivec2(2.0 * uBoardHalf + 2.0) - 1;
    return floor(texelFetch(uMemory, clamp(c, ivec2(0), n), 0).a * 255.0 / 16.0 + 0.5);
}
float wallMossAt(vec2 xy)
{
    if (uMemoryOn < 0.5) return 0.0;
    ivec2 c = ivec2(floor(xy + uBoardHalf + 1.0));
    ivec2 n = ivec2(2.0 * uBoardHalf + 2.0) - 1;
    return texelFetch(uMemory, clamp(c, ivec2(0), n), 0).b;
}

// Moss on stone is not one green: bright green cushions, olive and brown
// patches where it has dried, a grey-green crust where it is thin. Each in
// its own areas, larger than the stones.
vec3 mossTint(vec2 q)
{
    vec3 c = mix(srgb(vec3(0.20, 0.33, 0.10)), srgb(vec3(0.33, 0.31, 0.16)), smoothstep(0.38, 0.62, fbm(q * 0.9 + 21.0)));
    c = mix(c, srgb(vec3(0.31, 0.23, 0.13)), 0.85 * smoothstep(0.52, 0.72, fbm(q * 2.3 + 5.0)));
    c = mix(c, srgb(vec3(0.47, 0.49, 0.42)), 0.75 * smoothstep(0.58, 0.78, fbm(q * 3.7 + 13.0)));
    return c * (0.8 + 0.4 * noise(q * 9.0));
}

// Snow on a wall: not stripes, but a fringe hanging from the top edge (in
// lobes, with longer drips here and there), clumps caught on the ledges of
// rough rock, and a drift piled up at the foot.
float wallSnow(vec3 P, vec3 N, bool rock, float rimHeight)
{
    float c = uSnowCover;
    if (c < 0.005) return 0.0;
    vec2 n2 = normalize(N.xy + vec2(1e-4, 0.0));
    float along = dot(P.xy, vec2(-n2.y, n2.x));
    float behind = levelAt(P.xy - n2 * 0.45);   // the solid side
    float front = levelAt(P.xy + n2 * 0.45);    // the open side
    float top = rock ? behind : max(behind, front) + rimHeight;
    float foot = front;
    float dTop = top - P.z;
    float dFoot = P.z - foot;
    // The fringe from the top.
    float lobe = noise(vec2(along * 2.2, 1.7));
    float drip = smoothstep(0.55, 0.85, noise(vec2(along * 9.0, 3.1)));
    float hang = (0.05 + 0.20 * lobe * lobe + 0.30 * drip * lobe) * c * (rock ? 1.0 : 0.6);
    float edge = 0.02 * noise(vec2(along * 30.0, P.z * 30.0));
    float fringe = dTop > -0.05 ? 1.0 - smoothstep(hang * 0.7, hang + 0.01, dTop + edge) : 0.0;
    // Clumps on the ledges of the rock: short, flat, horizontal.
    float ledges = 0.0;
    if (rock) {
        float l = noise(vec2(along * 1.6, P.z * 7.0)) * (0.7 + 0.3 * noise(vec2(along * 6.0, P.z * 20.0)));
        // (in some stretches of the rock more than in others)
        float area = smoothstep(0.45, 0.75, noise(vec2(along * 0.35, P.z * 0.6) + 9.0));
        ledges = smoothstep(0.66, 0.72, l) * area * smoothstep(0.25, 0.7, c) * step(0.15, dTop);
    }
    // The drift at the foot.
    float driftH = (0.10 + 0.32 * noise(vec2(along * 0.7, 5.3))) * c;
    float drift = 1.0 - smoothstep(driftH * 0.6, driftH, dFoot + edge);
    return clamp(max(max(fringe, ledges * 0.9), drift), 0.0, 1.0) * smoothstep(0.0, 0.15, c);
}

float puddleAt(vec2 xy)
{
    bool onBoard = abs(xy.x) < uBoardHalf.x && abs(xy.y) < uBoardHalf.y;
    if (onBoard) {
        // In the hollows of the ground level, as deep as the game says.
        float p = textureLod(uPuddleMap, (xy + uBoardHalf) / (2.0 * uBoardHalf), 0.0).r;
        if (p < 0.01) return 0.0;
        float edge = noise(xy * 1.7) * 0.3 + noise(xy * 4.3) * 0.1;
        return smoothstep(0.25, 0.5, p + edge - 0.2);
    }
    if (uPuddles < 0.01) return 0.0;
    float n = noise(xy * 0.45) * 0.6 + noise(xy * 1.3 + 5.0) * 0.4;
    float level = 0.80 - 0.10 * uPuddles;
    return smoothstep(level, level + 0.05, n);
}

// The pond: distance from its shore in world units (> 0 in the water).
float pondDepth(vec2 xy)
{
    vec2 d = xy - uPond.xy;
    float a = atan(d.y, d.x);
    float r = uPond.z * (1.0 + uPondShape.x * sin(2.0 * a + uPondShape.y) + uPondShape.z * sin(3.0 * a + uPondShape.w)
                        + 0.04 * sin(5.0 * a + uPondShape.y + uPondShape.w));
    r += (noise(xy * 1.3) - 0.5) * 0.25;
    return r - length(d);
}

// The pond and its muddy shore: no grass there (0..1).
float pondCover(vec2 xy)
{
    if (uPond.z <= 0.0 || length(xy - uPond.xy) > uPond.z * 1.4 + 1.0) return 0.0;
    return smoothstep(-0.55, -0.25, pondDepth(xy));
}

// The glow of the town, seen in the direction `dir` (strongest towards it).
vec3 townGlowAt(vec3 dir)
{
    float az = dot(normalize(dir.xy + vec2(1e-5)), uTownDir);
    return uTownGlow * pow(max(az, 0.0), 5.0);
}

// Grass colour through the seasons.
vec3 seasonGrass(vec3 col)
{
    vec3 spring = col * vec3(0.92, 1.12, 0.92);
    vec3 summer = col * vec3(1.08, 1.02, 0.82);
    vec3 autumn = mix(col, col * vec3(1.55, 1.05, 0.45), 0.75);
    float g = dot(col, vec3(0.33));
    vec3 winter = mix(col, vec3(g) * vec3(1.0, 1.06, 0.9), 0.55) * 0.85;
    return spring * uSeason.x + summer * uSeason.y + autumn * uSeason.z + winter * uSeason.w;
}

// The rainbow, opposite the sun: in the sky and in the distant haze. It is
// centred well below the horizon, so that its arc rises just above it,
// where the cameras that see far away look.
vec3 rainbowColor(vec3 dir)
{
    if (uRainbow < 0.01) return vec3(0.0);
    vec2 away = -normalize(uSunDir.xy + vec2(1e-4));
    vec3 anti = normalize(vec3(away * 0.85, -0.53));
    float a = degrees(acos(clamp(dot(dir, anti), -1.0, 1.0)));
    float t = (a - 40.5) / 2.4;
    if (t <= 0.0 || t >= 1.0) return vec3(0.0);
    float hue = 0.75 * (1.0 - t);
    vec3 rb = clamp(abs(fract(hue + vec3(1.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
    return rb * sin(t * PI) * uRainbow * 0.55;
}

// Low clouds over the horizon: a slab of cloud marched along the view ray,
// shaped by noise (flat bases, rounded tops), lit by the sun or the moon
// with one sample towards the light, and from inside by the lightning.
// They show in the sky and, like the rainbow, through the far haze (where
// the chase camera sees its horizon).
uniform int uCloudSteps;      // march steps (0: none)
uniform vec4 uSkyFlash;       // lightning: xy direction of the strike (from the eye), w its light
uniform vec3 uCloudLightDir;  // the sun, or the moon at night
uniform vec3 uCloudLightCol;
uniform float uCloudDrop;    // how far below the horizon the far haze hides the meadow (the clouds rise from there)
// They are marched once per frame at a quarter of the resolution, into a
// texture over the view; the sky and the haze read it.
uniform sampler2D uCloudTex;
uniform mat4 uCloudViewProj;  // the view's (where to read it)
uniform float uCloudTexOn;

vec4 cloudsSeen(vec3 P)
{
    vec4 c = uCloudViewProj * vec4(P, 1.0);
    if (c.w <= 0.0) return vec4(0.0);
    return textureLod(uCloudTex, c.xy / c.w * 0.5 + 0.5, 0.0);
}

float cloudDensity(vec3 p, float cover)
{
    vec2 q = p.xy * 0.22 + uCloudOffset * 3.0;
    float base = noise(q) * 0.55 + noise(q * 2.03 + 5.2) * 0.30 + noise(q * 4.1 + p.z * 0.4) * 0.15;
    base = (base - 0.5) * 1.8 + 0.5;
    float h = clamp((p.z - 1.0) / 2.6, 0.0, 1.0);
    // Higher up, only the thickest columns remain: domes. Flat at the base.
    float d = base - cover - 0.40 * h * h - 0.2 * (1.0 - smoothstep(0.0, 0.1, h));
    // Ragged edges.
    d -= 0.10 * noise(q * 8.3 - p.z * 0.7);
    return clamp(d * 4.0, 0.0, 1.0);
}

// xyz: premultiplied colour, w: coverage.
vec4 skyClouds(vec3 dir)
{
    // The slab seen from far above it: its base rises from well below the
    // horizon (where the far haze hides the meadow).
    float zc = dir.z + uCloudDrop;
    if (uCloudSteps <= 0 || zc <= 0.004 || dir.z > 0.6) return vec4(0.0);
    float thick = 1.6 + 1.0 * uClouds;
    float t0 = 1.0 / zc;
    if (t0 > 200.0) return vec4(0.0);
    float t1 = min((1.0 + thick) / zc, t0 + 22.0);
    // Clear sky: a few clouds; overcast: many.
    float cover = mix(0.56, 0.2, uClouds);
    vec2 h2 = normalize(dir.xy + vec2(1e-5));
    float dt = (t1 - t0) / float(uCloudSteps);
    float jit = hash12(dir.xy * 3000.0 + dir.z * 917.0);
    vec3 L = uCloudLightDir;
    float mu = dot(dir, L);
    float phase = 0.6 + 1.5 * pow(max(mu, 0.0), 6.0) + 0.2 * mu;
    float gloom = clamp(uClouds * 0.55 + uRain * 0.45, 0.0, 1.0);
)GLSL"
R"GLSL(    vec3 amb = mix(uFogColor, uZenithColor, 0.4) * mix(0.95, 0.42, gloom);
    float flashAz = pow(max(dot(h2, uSkyFlash.xy), 0.0), 3.0);
    vec3 flashCol = vec3(0.75, 0.80, 1.0) * uSkyFlash.w * (0.3 + 1.6 * flashAz);
    vec3 acc = vec3(0.0);
    float T = 1.0;
    for (int i = 0; i < 16; ++i) {
        if (i >= uCloudSteps || T < 0.03) break;
        float t = t0 + (float(i) + jit) * dt;
        vec3 p = vec3(h2 * t, zc * t);
        float d = cloudDensity(p, cover);
        if (d <= 0.0) continue;
        // Towards the light: how much cloud is in the way.
        float dl = cloudDensity(p + L * 1.2, cover);
        float hfrac = clamp((p.z - 1.0) / thick, 0.0, 1.0);
        float lit = exp(-dl * 1.7) * (1.0 - 0.5 * exp(-d * 3.0));   // a little "powder" on the edges
        vec3 c = uCloudLightCol * lit * phase * 2.0 + amb * (0.45 + 0.6 * hfrac);
        // Lightning lights them from inside: the thick parts glow.
        c += flashCol * (0.4 + d);
        float a = 1.0 - exp(-d * dt * 0.9);
        acc += T * a * c;
        T *= 1.0 - a;
    }
    float cov = 1.0 - T;
    // Far away they melt into the haze over the horizon.
    float haze = smoothstep(40.0, 220.0, t0) * 0.85;
    acc = mix(acc, uFogColor * cov, haze);
    float fade = smoothstep(0.004, 0.02, zc) * (1.0 - 0.7 * haze) * (1.0 - smoothstep(0.35, 0.6, dir.z));
    return vec4(acc * fade, cov * fade);
}

// Banks of fog rolling in from the forest with the wind, some mornings:
// masses with gaps between them, lying low, lifting as the sun climbs.
uniform float uFogBank;      // 0..1 how thick (0: none)
uniform vec2 uFogBankDrift;  // how far their pattern has drifted
uniform vec3 uFogBankFront;  // xy: the way they roll (the wind), z: how far they have come
uniform vec2 uFogBankLayer;  // base and top of the layer
uniform int uFogBankSteps;   // samples along the view
uniform sampler2D uFogBankMap;   // their pattern (tiling noise, 64 cells wide)

float fogBankDensity(vec3 p)
{
    float n = textureLod(uFogBankMap, (p.xy - uFogBankDrift) / 64.0, 0.0).r;
    float bank = smoothstep(0.47, 0.62, n);
    // They have only come so far out of the forest.
    float s = dot(p.xy, uFogBankFront.xy);
    bank *= 1.0 - smoothstep(uFogBankFront.z - 7.0, uFogBankFront.z, s);
    // A billowing top, thinning out at the base as the layer lifts.
    float top = mix(uFogBankLayer.x + 0.6, uFogBankLayer.y, 0.35 + 0.65 * n);
    return bank * smoothstep(top, top - 0.9, p.z) * smoothstep(uFogBankLayer.x - 0.4, uFogBankLayer.x + 0.5, p.z);
}

// The fog between the eye and P: its colour, and how much it hides (a),
// from that many samples along the way.
vec4 fogBankAt(vec3 P, int steps)
{
#ifndef FX_FOG
    // (built in only when there is fog: it would cost on every pixel)
    return vec4(0.0);
#else
    if (uFogBank <= 0.0) return vec4(0.0);
    vec3 rd = P - uCameraPos;
    float len = length(rd);
    float zb = uFogBankLayer.x - 0.4;
    float zt = uFogBankLayer.y;
    float t0 = 0.0;
    float t1 = 1.0;
    if (abs(rd.z) > 1e-4) {
        float ta = (zb - uCameraPos.z) / rd.z;
        float tb = (zt - uCameraPos.z) / rd.z;
        t0 = max(t0, min(ta, tb));
        t1 = min(t1, max(ta, tb));
    } else if (uCameraPos.z < zb || uCameraPos.z > zt) {
        return vec4(0.0);
    }
    t1 = min(t1, t0 + 70.0 / max(len, 1e-3));
    if (t1 <= t0) return vec4(0.0);
    float dt = (t1 - t0) / float(steps);
    float jitter = 0.5;   // (no dithering: it showed as grain)
    float od = 0.0;
    for (int i = 0; i < 6; ++i) {
        if (i >= steps) break;
        od += fogBankDensity(uCameraPos + rd * (t0 + (float(i) + jitter) * dt));
    }
    od *= dt * len * 0.85 * uFogBank;
    float a = min(1.0 - exp(-od), 0.93);
    // Lit by the sky, and by the low sun shining through it.
    vec3 L = normalize(uSunDir);
    float toward = pow(max(dot(rd / max(len, 1e-3), L), 0.0), 5.0);
    return vec4(uFogColor * 1.06 + uSunColor * (0.05 + 0.22 * toward) * clamp(L.z * 5.0, 0.0, 1.0), a);
#endif
}

bool gFogBankPixel = true;   // false: the vertices did it (small things)

vec3 fogBanks(vec3 col, vec3 P)
{
#ifdef FX_FOG_PIXEL
    if (!gFogBankPixel) return col;
    vec4 f = fogBankAt(P, uFogBankSteps);
    return mix(col, f.rgb, f.a);
#else
    return col;
#endif
}

vec3 applyFog(vec3 col, vec3 P)
{
    col = fogBanks(col, P);
    // Distance from the board, so that the board itself always stays crisp.
    float d = max(length(P.xy) - uFogStart, 0.0) + max(P.z - 2.0 - uTerrainTop, 0.0);
    // Thicker low down, thinner higher up, drifting in slow banks.
    float banks = 0.55 + 0.9 * noise(P.xy * 0.045 + uWindScroll * 0.12 + 3.0);
    float low = 1.35 - 0.6 * smoothstep(0.0, 6.0, P.z);
    // Clear air up to the start, then a fast wall of haze: squared
    // exponential (from 10 % to 90 % over about 1.2 / k).
    float k = uFogDensity * 1.6 * banks * low;
    float f = 1.0 - exp(-(d * k) * (d * k));
    // The rainbow shows in front of everything far away.
    vec3 toP = P - uCameraPos;
    col += rainbowColor(normalize(toP)) * smoothstep(11.0, 20.0, length(toP));
    // Dawn: mist lying low, in the hollows and on the ground level.
    if (uGroundMist > 0.0) {
        float low = exp(-max(P.z, 0.0) * 1.6) * (0.75 + 0.25 * noise(P.xy * 0.4 + uTime * 0.05));
        float m = uGroundMist * low * (1.0 - exp(-length(toP) * 0.05)) * 0.55;
        col = mix(col, uFogColor * 1.05, clamp(m, 0.0, 0.5));
    }
    col = mix(col, uFogColor + rainbowColor(normalize(toP)), clamp(f, 0.0, 1.0));
    // The low clouds over the horizon show through the far haze.
    if (f > 0.02 && uCloudTexOn > 0.5) {
        vec4 cl = cloudsSeen(P);
        col = mix(col, col * (1.0 - cl.w) + cl.rgb, smoothstep(0.0, 0.6, f));
    }
    // At night the haze is lit by the town, low on the horizon.
    if (uTownGlow.r > 0.0 && f > 0.01) col += townGlowAt(toP) * min(f, 1.0) * 0.45 * exp(-max(P.z, 0.0) * 0.08);
    // In fog or mist the lamps glow: light scattered around them, along
    // the way from the eye.
    float foggy = smoothstep(0.05, 0.13, uFogDensity) + uGroundMist;
    if (foggy > 0.0) {
        float len = length(toP);
        vec3 dir = toP / max(len, 1e-4);
        for (int i = 0; i < 4; ++i) {
            if (uLampOn[i] <= 0.0) continue;
            vec3 toL = uLampPos[i] - uCameraPos;
            float t = clamp(dot(toL, dir), 0.0, len);
            vec3 q = uCameraPos + dir * t - uLampPos[i];
            col += uLampColor * uLampOn[i] * 0.05 * foggy * exp(-dot(q, q) * 0.5);
        }
    }
    return col;
}
)GLSL";

// Sun shadows and the lighting model, shared by the lit and grass programs.
const char* const kLighting = R"GLSL(
uniform mat4 uLightViewProj;
uniform sampler2DShadow uShadowMap;
uniform float uShadowTexel;
// A second, sharper shadow map around what the camera looks at.
uniform mat4 uLightViewProjNear;
uniform sampler2DShadow uShadowMapNear;
uniform float uShadowNearOn;
uniform sampler2D uTrail;    // where the snake went through the grass
// The street lamps' shadows: one map for each lamp (a quarter of the texture
// each), looking straight down from its lantern.
uniform mat4 uLampViewProj[4];
uniform sampler2DShadow uLampShadow;        // what stands still
uniform sampler2DShadow uLampShadowMoving;  // what moves
uniform float uLampShadowOn;

float lampShadow(int i, vec3 P, vec3 N, float dist)
{
    if (uLampShadowOn < 0.5) return 1.0;
    // (the texels grow with the distance from the lamp, so does the offset)
    vec4 lp = uLampViewProj[i] * vec4(P + N * (0.025 + 0.012 * dist), 1.0);
    if (lp.w <= 0.0) return 1.0;
    vec3 c = lp.xyz / lp.w;
    float edge = 1.0 - max(abs(c.x), abs(c.y));
    if (edge <= 0.0 || c.z > 1.0) return 1.0;
    c = c * 0.5 + 0.5;
    const float texel = 1.0 / 2048.0;
    vec2 base = vec2(float(i & 1), float(i >> 1)) * 0.5;
    vec2 lo = base + 2.0 * texel;
    vec2 hi = base + 0.5 - 2.0 * texel;
    // Soft edges (the lantern is not a point): four taps of 2x2.
    float a = hash12(gl_FragCoord.xy) * 6.2831;
    mat2 rot = mat2(cos(a), sin(a), -sin(a), cos(a));
    float s = 0.0;
    for (int k = 0; k < 4; ++k) {
        vec2 o = rot * vec2(k == 0 ? -1.0 : k == 1 ? 1.0 : 0.0, k == 2 ? -1.0 : k == 3 ? 1.0 : 0.0) * 1.6 * texel;
        vec3 at = vec3(clamp(base + c.xy * 0.5 + o, lo, hi), c.z - 0.00005);
        s += texture(uLampShadow, at) * texture(uLampShadowMoving, at);
    }
    return mix(1.0, s * 0.25, smoothstep(0.0, 0.08, edge));
}

// Shadows of the clouds drifting over the land.
float cloudShadow(vec3 P)
{
    if (uClouds < 0.02) return 1.0;
    vec3 L = normalize(uSunDir);
    vec2 q = P.xy + L.xy / max(L.z, 0.2) * (30.0 - P.z);
    float c = fbm(q * 0.08 + uCloudOffset * 3.0);
    float t = 1.0 - uClouds * 0.92;
    return 1.0 - 0.7 * smoothstep(t - 0.1, t + 0.1, c);
}

float trailAt(vec2 xy)
{
    vec2 t = (xy + uBoardHalf) / (2.0 * uBoardHalf);
    if (t.x <= 0.0 || t.y <= 0.0 || t.x >= 1.0 || t.y >= 1.0) return 0.0;
    return textureLod(uTrail, t, 0.0).r;
}

float pcf(sampler2DShadow map, vec3 c)
{
    float sum = 0.0;
    float a = hash12(gl_FragCoord.xy) * 6.2831;
    mat2 rot = mat2(cos(a), sin(a), -sin(a), cos(a));
    for (int x = -2; x <= 2; ++x)
        for (int y = -2; y <= 2; ++y) {
            vec2 o = rot * vec2(float(x), float(y)) * uShadowTexel * (1.1 + 2.5 * uClouds);
            sum += texture(map, vec3(c.xy + o, c.z - 0.0006));
        }
    return sum / 25.0;
}

// Shadows that soften with distance (contact hardening, like PCSS): a few
// taps look for what casts the shadow and how far above it is (comparisons
// at a few depths: no depth read needed), then the filter is as wide as
// the penumbra: sharp at the foot of a tree or under the snake, soft at
// the tip of a tree's shadow.
uniform int uSoftShadows;        // 0: plain filter, 1: simple (Medium, Low), 2: full (High)
uniform vec2 uShadowFarWorld;    // the far map: one texel, and its depth range (world units)
uniform vec2 uShadowNearWorld;   // the near map, the same

// How the depth in the map changes across it, on the plane of the surface
// (normal N): the taps around a point compare with the surface there, not
// with a flat disc (which would shade itself).
vec2 receiverSlope(mat4 M, vec3 N)
{
    vec3 r0 = vec3(M[0][0], M[1][0], M[2][0]);
    vec3 r1 = vec3(M[0][1], M[1][1], M[2][1]);
    vec3 r2 = vec3(M[0][2], M[1][2], M[2][2]);
    float l0 = length(r0), l1 = length(r1);
    vec3 u = r0 / l0, v = r1 / l1;
    vec3 ld = normalize(cross(u, v));
    float nl = dot(N, ld);
    nl = sign(nl + 1e-6) * max(abs(nl), 0.25);
    vec2 g = -dot(r2, ld) * vec2(dot(N, u) / l0, dot(N, v) / l1) / nl;
    return g;
}

// Points spread evenly over a disc (Vogel), turned for each pixel.
const vec2 kSearch[4] = vec2[4](vec2(0.3536, 0.0000), vec2(-0.4515, 0.4137), vec2(0.0691, -0.7875), vec2(0.5691, 0.7423));
const vec2 kFilter5[5] = vec2[5](vec2(0.3162, 0.0000), vec2(-0.4039, 0.3700), vec2(0.0618, -0.7044), vec2(0.5091, 0.6640), vec2(-0.9342, -0.1652));
const vec2 kFilter[6] = vec2[6](vec2(0.2887, 0.0000), vec2(-0.3687, 0.3377), vec2(0.0564, -0.6430), vec2(0.4647, 0.6061), vec2(-0.8528, -0.1508), vec2(0.8078, -0.5139));

float pcss(sampler2DShadow map, vec3 c, float bias, vec2 world, vec2 slope)
{
    bool full = uSoftShadows > 1;
    int n = full ? 4 : 3;
    float a = hash12(gl_FragCoord.xy) * 6.2831;
    mat2 rot = mat2(cos(a), sin(a), -sin(a), cos(a));
    float toUv = uShadowTexel / world.x;   // world units to map coordinates
    // How far the search reaches: the widest penumbra (world units).
    float reach = 0.15;
    float rs = reach * toUv;
    float z0 = c.z - bias;
    // Is anything above? The point itself (thin things: a lamp post), then
    // a disc around.
    float b0 = 1.0 - texture(map, vec3(c.xy, z0));
    vec2 o[4];
    for (int i = 0; i < 4; ++i) {
        if (i >= n) break;
        o[i] = rot * kSearch[i] * rs;
        b0 += 1.0 - texture(map, vec3(c.xy + o[i], z0 + dot(slope, o[i])));
    }
    // Nothing: in the sun. Everything: in the shade (the filter would not
    // reach further than the search).
    if (b0 < 0.01) return 1.0;
    if (b0 > float(n) + 0.99) return 0.0;
    // How high above: the share of what is more than 1 higher up.
    float d1 = 1.0 / world.y;
    float b1 = 1.0 - texture(map, vec3(c.xy, z0 - d1));
    for (int i = 0; i < 4; ++i) {
        if (i >= n) break;
        b1 += 1.0 - texture(map, vec3(c.xy + o[i], z0 + dot(slope, o[i]) - d1));
    }
    float dist = ((b0 - b1) * 0.4 + b1 * 2.8) / b0;
    // The penumbra grows with that distance (the sun is not a point).
    // (the sun's disc: about 0.01 per unit of height; a little more, for
    // the look, but not so much that small high things lose their shadow)
    float pen = clamp(0.008 + dist * 0.013, 1.6 * world.x, reach) * (1.0 + 1.5 * uClouds) * toUv;
    int m = full ? 6 : 5;
    float sum = 0.0;
    mat2 rot2 = mat2(rot[1], -rot[0]) * pen;   // (a quarter turn from the search)
    for (int i = 0; i < 6; ++i) {
        if (i >= m) break;
        vec2 f = rot2 * (full ? kFilter[i] : kFilter5[i]);
        sum += texture(map, vec3(c.xy + f, z0 + dot(slope, f)));
    }
    return sum / float(m);
}

float shadowFar(vec3 P, vec3 N);

float shadowAt(vec3 P, vec3 N)
{
    if (uShadowNearOn > 0.5) {
        vec4 lp = uLightViewProjNear * vec4(P + N * 0.02, 1.0);
        vec3 c = lp.xyz / lp.w * 0.5 + 0.5;
        vec2 edge = min(c.xy, 1.0 - c.xy);
        float inside = smoothstep(0.02, 0.08, min(edge.x, edge.y));
        if (inside > 0.0 && c.z <= 1.0) {
            float near = uSoftShadows > 0 ? pcss(uShadowMapNear, c, 0.0006, uShadowNearWorld, receiverSlope(uLightViewProjNear, N)) : pcf(uShadowMapNear, c);
            return inside >= 1.0 ? near : mix(shadowFar(P, N), near, inside);
        }
    }
    return shadowFar(P, N);
}

float shadowFar(vec3 P, vec3 N)
{
    vec4 lp = uLightViewProj * vec4(P + N * 0.03, 1.0);
    vec3 c = lp.xyz / lp.w * 0.5 + 0.5;
    if (c.z > 1.0 || c.x < 0.0 || c.y < 0.0 || c.x > 1.0 || c.y > 1.0) return 1.0;
    if (uSoftShadows > 0) return pcss(uShadowMap, c, 0.0008, uShadowFarWorld, receiverSlope(uLightViewProj, N));
    // Rotated grid PCF: soft shadow edges.
    float sum = 0.0;
    float a = hash12(gl_FragCoord.xy) * 6.2831;
    mat2 rot = mat2(cos(a), sin(a), -sin(a), cos(a));
    for (int x = -2; x <= 2; ++x)
        for (int y = -2; y <= 2; ++y) {
            vec2 o = rot * vec2(float(x), float(y)) * uShadowTexel * 1.1;
            sum += texture(uShadowMap, vec3(c.xy + o, c.z - 0.0008));
        }
    return sum / 25.0;
}

vec3 lighting(vec3 albedo, vec3 N, vec3 P, float shininess, float specular, float shadow, float ao)
{
    vec3 V = normalize(uCameraPos - P);
    vec3 L = normalize(uSunDir);
    float ndl = max(dot(N, L), 0.0);
    vec3 H = normalize(L + V);
    float nh = max(dot(N, H), 0.0);
    float fresnel = 0.04 + 0.96 * pow(1.0 - max(dot(N, V), 0.0), 5.0);

    vec3 hemi = mix(uGroundColor, uSkyColor, N.z * 0.5 + 0.5);
    float fill = max(dot(N, normalize(uFillDir)), 0.0);

    // (under a grey sky the shadows soften and fade)
    shadow = mix(shadow, 1.0, 0.35 * smoothstep(0.4, 1.0, uClouds));
    vec3 col = albedo * (uSunColor * ndl * shadow + uFillColor * fill + hemi * ao);
    float spec = specular * (shininess + 8.0) / (8.0 * PI) * pow(nh, shininess);
    col += uSunColor * spec * ndl * shadow * mix(0.6, 1.0, fresnel);
    // A touch of sky reflection on glossy things.
    col += uSkyColor * fresnel * specular * 0.35 * ao;
    // The street lamps: each one lights its corner of the board, downwards.
    for (int i = 0; i < 4; ++i) {
        if (uLampOn[i] <= 0.0) continue;
        vec3 d = uLampPos[i] - P;
        float dist2 = dot(d, d);
        vec3 Ll = d * inversesqrt(max(dist2, 1e-4));
        float cone = smoothstep(0.12, 0.55, Ll.z);
        float reach = 1.0 - smoothstep(0.45 * uLampRange, uLampRange, length(d.xy));
        vec3 c = uLampColor * uLampOn[i] * cone * reach / (1.0 + 0.06 * dist2);
        if (c.r + c.g + c.b < 0.002) continue;
        c *= lampShadow(i, P, N, sqrt(dist2));
        float nl = max(dot(N, Ll), 0.0);
        vec3 Hl = normalize(Ll + V);
        col += albedo * c * nl;
        col += c * specular * (shininess + 8.0) / (8.0 * PI) * pow(max(dot(N, Hl), 0.0), shininess) * nl;
    }
    // A small warm light (the golden apple glows at night).
    if (uGlowColor.r + uGlowColor.g + uGlowColor.b > 0.0) {
        vec3 d = uGlowPos - P;
        float dist2 = dot(d, d);
        vec3 Lg = d * inversesqrt(max(dist2, 1e-4));
        col += albedo * uGlowColor * max(dot(N, Lg) * 0.8 + 0.2, 0.0) / (1.0 + dist2 * 1.2);
    }
    return col;
}

uniform vec3 uWade[2];      // snakes wading in a puddle: x, y, strength

// Water rings where the rain drops fall in the puddles, and around a snake
// wading through one.
vec2 ripples(vec2 xy)
{
    vec2 wade = vec2(0.0);
    for (int i = 0; i < 2; ++i) {
        if (uWade[i].z <= 0.0) continue;
        vec2 d = xy - uWade[i].xy;
        float r = length(d);
        float w = sin(r * 22.0 - uTime * 9.0) * exp(-r * 1.6) * uWade[i].z;
        wade += d / max(r, 1e-3) * w * 0.45;
    }
    vec2 q = xy * 3.0;
    vec2 id = floor(q);
    vec2 f = fract(q) - 0.5;
    float t = fract(uTime * 1.2 + hash12(id) * 7.0);
    vec2 c = (vec2(hash12(id + 3.1), hash12(id + 7.7)) - 0.5) * 0.5;
    vec2 d = f - c;
    float r = length(d);
    float front = t * 0.45;
    float wave = sin((r - front) * 70.0) * exp(-t * 3.5) * (1.0 - smoothstep(0.0, 0.08, abs(r - front)));
    return d / max(r, 1e-3) * wave * 0.4 * uRain + wade;
}
)GLSL";


// ---------------------------------------------------------------------------
// Water and frost: rings of the rain on the water, ice with cracks and
// bubbles, feathery frost crystals growing on the stones and the puddles.
// ---------------------------------------------------------------------------
const char* const kWaterFrost = R"GLSL(
uniform float uRainHeavy;    // 0..1: heavy rain (more rings on the water)
uniform float uFrostGrow;    // 0..1: frost crystals grown (cold clear nights)
// The waterfalls off the levels: where each one leaves the edge (xyz) and
// how much runs (w); towards the drop (xy), its width (z), its drop (w).
uniform int uFallCount;
uniform vec4 uFallLip[8];
uniform vec4 uFallOut[8];

// The water of a waterfall on the ground: a little pool on the upper level,
// just behind the edge, narrowing into the spill over the lip (where it
// comes from), and a pool where it lands on the level below. They fill as
// the fall starts running, and dry with it.
float fallPool(vec3 P)
{
    float best = 0.0;
    for (int i = 0; i < 8; ++i) {
        if (i >= uFallCount) break;
        vec4 L = uFallLip[i];
        if (L.w <= 0.01) continue;
        vec2 o = uFallOut[i].xy;
        vec2 side = vec2(-o.y, o.x);
        float size = 0.2 + 0.2 * L.w;
        float e = noise(P.xy * 7.0 + float(i) * 3.1) * 0.3 + noise(P.xy * 19.0) * 0.1;
        float wet = smoothstep(0.0, 0.25, L.w);
        vec2 d = P.xy - L.xy;
        float along = dot(d, side);
        if (abs(P.z - L.z) < 0.06) {
            // Up: behind the lip.
            float back = -dot(d, o);
            if (back < -0.02 || back > 0.9) continue;
            float r = length(vec2(along / (size * 1.4), (back - size * 0.9) / size));
            float pool = 1.0 - smoothstep(0.7, 1.0, r + e - 0.15);
            // The spill: as wide as the fall, from the pool to the lip.
            float halfW = max(uFallOut[i].z * 0.5, 0.05);
            float spill = (1.0 - smoothstep(halfW * 0.7, halfW * 1.2, abs(along) + e * 0.05)) * (1.0 - smoothstep(size, size * 1.6, back));
            best = max(best, max(pool, spill) * wet);
        } else if (abs(P.z - (L.z - uFallOut[i].w)) < 0.06) {
            // Down: where it lands, against the foot of the wall, spreading
            // out (a little bigger than the one above: it splashes).
            float ahead = dot(d, o);
            if (ahead < -0.02 || ahead > 1.4) continue;
            float s2 = size * 1.35;
            float r = length(vec2(along / (s2 * 1.5), (ahead - s2 * 0.75) / s2));
            best = max(best, (1.0 - smoothstep(0.7, 1.0, r + e - 0.15)) * wet);
        }
    }
    return best;
}

// Rings spreading where the drops fall in the water: a few layers of drops,
// each in its own cell, at its own moment. xy: tilt of the water, z: crest.
vec3 rainRings(vec2 xy)
{
    if (uRain < 0.02) return vec3(0.0);
    vec3 acc = vec3(0.0);
    int layers = uRainHeavy > 0.25 ? 3 : 2;
    for (int k = 0; k < 3; ++k) {
        if (k >= layers) break;
        float fk = float(k);
        vec2 q = xy * (2.3 + 1.2 * fk) + vec2(fk * 17.3, fk * 9.1);
        vec2 id = floor(q);
        vec2 f = fract(q);
        float h = hash12(id + fk * 13.0);
        float speed = 0.8 + 0.7 * h;
        float cyc = uTime * speed + h * 9.0;
        float t = fract(cyc);
        float n = floor(cyc);
        // Not every cell has a drop every time: more in heavy rain.
        float on = step(hash12(id + n * 1.7), 0.25 + 0.75 * uRain * (0.55 + 0.45 * uRainHeavy));
        vec2 c = 0.3 + 0.4 * vec2(hash12(id + n * 3.1), hash12(id + n * 7.7 + 1.3));
        vec2 d = f - c;
        float r = length(d);
        float fade = (1.0 - t) * (1.0 - t) * on;
        float x1 = (r - t * 0.26) * 38.0;
        float x2 = (r - max(t - 0.18, 0.0) * 0.26) * 46.0;
        float wave = exp(-x1 * x1) * fade + exp(-x2 * x2) * fade * 0.5 * step(0.18, t);
        acc.xy += d / max(r, 1e-3) * wave * 0.55;
        acc.z += wave;
    }
    return acc * min(1.0, uRain * 1.3);
}

// How deep in a puddle: 0 at its edge .. 1 well inside (as puddleAt).
float puddleDepth(vec2 xy)
{
    bool onBoard = abs(xy.x) < uBoardHalf.x && abs(xy.y) < uBoardHalf.y;
    if (onBoard) {
        float p = textureLod(uPuddleMap, (xy + uBoardHalf) / (2.0 * uBoardHalf), 0.0).r;
        float edge = noise(xy * 1.7) * 0.3 + noise(xy * 4.3) * 0.1;
        return (p + edge - 0.2 - 0.3) / 0.6;
    }
    float n = noise(xy * 0.45) * 0.6 + noise(xy * 1.3 + 5.0) * 0.4;
    return (n - (0.80 - 0.10 * uPuddles) - 0.02) / 0.12;
}

// Ice: cracks along the edges of irregular cells.
float iceCracks(vec2 xy)
{
    vec2 q = xy * 2.4;
    vec2 id = floor(q);
    vec2 f = fract(q);
    float d1 = 8.0;
    float d2 = 8.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            vec2 cid = id + vec2(float(i), float(j));
            vec2 c = vec2(float(i), float(j)) + 0.15 + 0.7 * vec2(hash12(cid + 2.3), hash12(cid + 8.9));
            float d = length(f - c);
            if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) { d2 = d; }
        }
    float crack = 1.0 - smoothstep(0.0, 0.03, d2 - d1);
    // (not every edge has cracked)
    return crack * smoothstep(0.35, 0.6, noise(xy * 1.7 + 4.0));
}

// Air bubbles trapped in the ice, at two depths (they move with the view).
float iceBubbles(vec2 xy, vec3 V)
{
    float b = 0.0;
    for (int k = 0; k < 2; ++k) {
        float fk = float(k);
        float depth = 0.025 + 0.035 * fk;
        vec2 q = (xy - V.xy / max(V.z, 0.25) * depth) * (5.0 + 3.5 * fk);
        vec2 id = floor(q);
        vec2 f = fract(q) - 0.5;
        if (hash12(id + 31.0 * fk) < 0.55) continue;
        vec2 c = (vec2(hash12(id + 1.7), hash12(id + 4.1)) - 0.5) * 0.45;
        float r = 0.07 + 0.13 * hash12(id + 8.3);
        float dd = length(f - c);
        float disc = 1.0 - smoothstep(r * 0.8, r, dd);
        float rim = smoothstep(r * 0.45, r * 0.9, dd) * disc;
        b += disc * 0.3 + rim * 0.7;
    }
    return min(b, 1.0);
}

// Feathery frost: fronds of crystals (six branches from a seed, barbs
// slanting to their tips), baked into uFrostMap (4 cells of q wide): r is
// how grown the frost must be for a point to be reached, g the crystal
// there. `px`: the size of a pixel in q (to pick the level of detail).
uniform sampler2D uFrostMap;
float frostFern(vec2 q, float grow, float px)
{
    vec4 t = textureLod(uFrostMap, q * 0.25, log2(max(px * 64.0, 1.0)));   // (px: the sum of two)
    return t.g * smoothstep(t.r - 0.06, t.r + 0.02, grow);
}
)GLSL";

const char* const kLitFragmentBody = R"GLSL(
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in vec3 vTangent;
in vec3 vLocalPos;
in vec4 vFogBank;

out vec4 fragColor;

uniform int uMaterial;
uniform vec3 uColor;
uniform vec3 uEmissive;      // light given off (the lamps' glass)
uniform float uRot;          // the apple goes bad (summer): 0 fresh .. 1 rotten
uniform float uGloss;        // a wet, glistening skin (the frog in the rain)
uniform float uSkinWet;      // the snake: wet (rain, puddles), dusty (summer), snowy
uniform float uSkinDust;
uniform float uSkinSnow;
uniform sampler2D uReflection;   // the scene seen in the water (mirrored), when there is water
uniform float uReflectionOn;
uniform vec2 uViewSize;
uniform float uIce;          // 0..1: the puddles are frozen
uniform float uFlash;        // death flash
uniform float uAlpha;        // < 1: see-through (premultiplied output)
uniform float uShed;         // 0..1: the skin gets dull before shedding
uniform vec3 uEyeForward;
uniform vec3 uEyeUp;
uniform int uReceiveShadow;
uniform int uSpecies;        // snake: 0 grass snake, 1 tree python, 2 coral, 3 albino, 4 viper, 5 golden, 6 black racer (wild)
uniform float uScare;        // 0..1: frightened, the colours go dark
uniform vec3 uIris;          // colour of the snake's eyes
uniform int uFoliageKind;    // 0 round tree, 1 conifer
uniform vec4 uHide;          // farm animals: rgb the colour of the patches, a their pattern (0: none)

vec2 gScaleUV = vec2(0.0);   // set by skin(), for the shimmer

// ---------------------------------------------------------------------------
// Snake skin: overlapping diamond scales, a diamond-back pattern, a pale
// belly with wide ventral plates. uv.x runs along the body (cells), uv.y
// around it (0.25 = back, 0.75 = belly).
// ---------------------------------------------------------------------------
float scaleHeight(vec2 uv, bool head, out float edge, out float belly)
{
    float top = sin(uv.y * 2.0 * PI);
    belly = (1.0 - smoothstep(-0.80, -0.55, top));

    vec2 density = head ? vec2(15.0, 30.0) : vec2(10.0, 24.0);
    vec2 q = uv * density;
    vec2 f = fract(vec2(q.x + q.y, q.x - q.y) * 0.5) - 0.5;
    float d = max(abs(f.x), abs(f.y)) * 2.0;          // 0 centre .. 1 border
    // Overlapping look: the front of each scale is raised.
    float h = (1.0 - d * d * d) * (0.75 + 0.25 * (f.x + f.y + 0.5));
    edge = smoothstep(0.84, 1.0, d);

    // Ventral plates under the belly: wide, overlapping, each with a clear edge.
    float plate = fract(uv.x * 6.0);
    float plateH = smoothstep(0.0, 0.18, plate) * (1.0 - 0.6 * plate);
    float plateEdge = 1.0 - smoothstep(0.0, 0.08, plate);
    h = mix(h, plateH, belly);
    edge = mix(edge, plateEdge, belly);
    return h;
}

void skin(vec2 uv, bool head, inout vec3 albedo, inout vec3 N, inout float shin,
          inout float spec, inout float ao)
{
    float edge;
    float belly;
    float h = scaleHeight(uv, head, edge, belly);

    // Bump mapping from the height field.
    float e1, b1;
    vec2 du = vec2(0.004, 0.0);
    vec2 dv = vec2(0.0, 0.003);
    float hu = scaleHeight(uv + du, head, e1, b1);
    float hv = scaleHeight(uv + dv, head, e1, b1);
    vec3 T = normalize(vTangent - N * dot(vTangent, N));
    vec3 B = normalize(cross(N, T));
    N = normalize(N - 0.06 * ((hu - h) / du.x * T + (hv - h) / dv.y * B) * 0.09);

    float top = sin(uv.y * 2.0 * PI);
    vec3 backCol = srgb(vec3(0.36, 0.48, 0.16));
    vec3 sideCol = srgb(vec3(0.62, 0.66, 0.24));
    vec3 bellyCol = srgb(vec3(0.93, 0.85, 0.56));
    vec3 col = mix(sideCol, backCol, smoothstep(-0.1, 0.9, top));

    // Signed angular distance from the spine, in cells (circumference ~ 1.8).
    float ang = fract(uv.y - 0.25 + 0.5) - 0.5;
    float across = ang * 1.8;

    if (!head) {
        // Diamond back pattern.
        float period = 0.9;
        float a = (fract(uv.x / period) - 0.5) * period;
        float wob = 0.08 * (noise(vec2(uv.x * 3.0, uv.y * 9.0)) - 0.5);
        float dd = abs(a) / 0.34 + abs(across) / 0.26 + wob;
        float ring = smoothstep(0.70, 0.80, dd) * (1.0 - smoothstep(0.92, 1.02, dd));
        float core = 1.0 - smoothstep(0.66, 0.76, dd);
        vec3 coreCol = mix(srgb(vec3(0.30, 0.22, 0.09)), srgb(vec3(0.16, 0.12, 0.05)), (1.0 - smoothstep(0.0, 0.6, dd)));
        col = mix(col, coreCol, core * 0.9);
        col = mix(col, srgb(vec3(0.86, 0.80, 0.46)), ring * 0.65);
        // Dark spots on the flanks, between the diamonds.
        float a2 = (fract(uv.x / period + 0.5) - 0.5) * period;
        float side = min(abs(across - 0.45), abs(across + 0.45));
        float spot = 1.0 - smoothstep(0.75, 1.0, length(vec2(a2 / 0.2, side / 0.12)));
        col = mix(col, srgb(vec3(0.24, 0.18, 0.08)), spot * 0.6);
    } else {
        // Dark chevron on top of the head, and a dark band through the eyes.
        float chev = abs(uv.x - 0.02 + abs(across) * 0.9);
        float mark = (1.0 - smoothstep(0.035, 0.05, chev)) * smoothstep(0.1, 0.5, top);
        col = mix(col, srgb(vec3(0.14, 0.12, 0.05)), mark * 0.9);
        float band = (1.0 - smoothstep(0.02, 0.05, abs(top - 0.15))) * smoothstep(0.0, 0.08, uv.x);
        col = mix(col, srgb(vec3(0.12, 0.10, 0.05)), band * 0.75);
        col = mix(col, srgb(vec3(0.78, 0.76, 0.40)), smoothstep(0.3, 0.45, uv.x) * 0.4);
    }

    // Other species.
    if (uSpecies == 1) {
        // Green tree python: bright green, white specks and a dashed spine.
        col = mix(srgb(vec3(0.32, 0.66, 0.10)), srgb(vec3(0.10, 0.52, 0.12)), smoothstep(-0.1, 0.9, top));
        bellyCol = srgb(vec3(0.88, 0.86, 0.30));
        if (!head) {
            vec2 q = vec2(uv.x * 3.0, across * 6.0);
            float speck = step(0.7, hash12(floor(q))) * (1.0 - smoothstep(0.15, 0.3, length(fract(q) - 0.5)));
            float dash = (1.0 - smoothstep(0.03, 0.06, abs(across))) * step(0.5, fract(uv.x * 1.3));
            col = mix(col, srgb(vec3(0.95, 0.97, 0.9)), max(speck * (1.0 - smoothstep(0.2, 0.6, abs(across))), dash) * 0.9);
        }
    } else if (uSpecies == 2) {
        // Coral snake: red, yellow and black rings.
        float b = fract(uv.x / 1.2);
        vec3 red = srgb(vec3(0.80, 0.10, 0.06));
        vec3 yel = srgb(vec3(0.95, 0.80, 0.15));
        vec3 blk = srgb(vec3(0.04, 0.04, 0.04));
        col = b < 0.45 ? red : (b < 0.53 ? yel : (b < 0.92 ? blk : yel));
        if (head) col = uv.x > 0.22 ? blk : yel;
        bellyCol = col * 0.85 + 0.03;
    } else if (uSpecies == 3) {
        // Albino: cream, the pattern only a pale shadow.
        float dark = 1.0 - dot(col, vec3(0.3, 0.6, 0.1)) / 0.35;
        col = mix(srgb(vec3(0.96, 0.92, 0.82)), srgb(vec3(0.95, 0.80, 0.50)), clamp(dark, 0.0, 1.0) * 0.6);
        bellyCol = srgb(vec3(0.98, 0.95, 0.90));
    } else if (uSpecies == 4) {
        // Viper: grey brown with a dark zigzag along the back.
        col = mix(srgb(vec3(0.58, 0.50, 0.42)), srgb(vec3(0.46, 0.41, 0.35)), smoothstep(-0.1, 0.9, top));
        bellyCol = srgb(vec3(0.33, 0.31, 0.30));
        if (!head) {
            float zig = abs(across - 0.16 * (abs(fract(uv.x * 1.6) - 0.5) * 4.0 - 1.0));
            col = mix(col, srgb(vec3(0.08, 0.06, 0.05)), 1.0 - smoothstep(0.06, 0.1, zig));
        } else {
            float x = abs(abs(across) - (0.3 - uv.x * 0.8));
            col = mix(col, srgb(vec3(0.08, 0.06, 0.05)), (1.0 - smoothstep(0.03, 0.06, x)) * step(0.0, uv.x));
        }
    } else if (uSpecies == 6) {
        // The wild black racer: glossy blue-black, a yellow collar.
        col = mix(srgb(vec3(0.025, 0.028, 0.04)), srgb(vec3(0.06, 0.07, 0.10)), smoothstep(-0.2, 0.9, top));
        bellyCol = srgb(vec3(0.20, 0.21, 0.24));
        float collar = head ? smoothstep(0.02, -0.04, uv.x) : (1.0 - smoothstep(0.03, 0.07, abs(uv.x + 0.36)));
        col = mix(col, srgb(vec3(0.95, 0.80, 0.18)), collar * smoothstep(-0.9, -0.2, top) * 0.95);
    } else if (uSpecies == 5) {
        // Golden: the reward for filling a whole board.
        float dark = 1.0 - dot(col, vec3(0.3, 0.6, 0.1)) / 0.35;
        col = mix(srgb(vec3(0.98, 0.74, 0.20)), srgb(vec3(0.45, 0.28, 0.05)), clamp(dark, 0.0, 1.0));
        bellyCol = srgb(vec3(1.0, 0.86, 0.45));
    }

    col = mix(col, bellyCol, belly);
    // Small per-scale colour variation, darker gaps between scales.
    col *= 0.9 + 0.2 * hash12(floor(uv * vec2(10.0, 24.0)));
    col *= mix(1.0, 0.68, edge);

    // Before shedding, the old skin turns milky and dull.
    float lum = dot(col, vec3(0.3, 0.6, 0.1));
    col = mix(col, vec3(lum) * vec3(0.95, 1.0, 1.08) * 1.25 + srgb(vec3(0.10, 0.11, 0.12)), uShed * 0.6);
    gScaleUV = uv;

    albedo = col;
    shin = mix(30.0, 90.0, h) * (1.0 - 0.5 * edge) * (1.0 - 0.6 * uShed);
    spec = mix(0.45, 0.25, belly) * (1.0 - 0.7 * edge) * (1.0 - 0.7 * uShed);
    if (uSpecies == 5) {
        shin *= 2.0;
        spec *= 3.0;
    }
    if (uSpecies == 6) {
        shin *= 1.6;
        spec *= 2.2;
    }
    // Frightened: darker, duller colours.
    albedo = mix(albedo, vec3(dot(albedo, vec3(0.3, 0.6, 0.1))) * 0.55, uScare * 0.6);
    // Contact darkening where the body touches the ground.
    ao *= mix(0.55, 1.0, smoothstep(-1.0, -0.2, top));
    // The belly plates: a pale cream with darker edges, a soft sheen.
    albedo = mix(albedo, albedo * (0.85 + 0.15 * hash12(vec2(floor(uv.x * 6.0), 3.0))), belly);
    // Wet: darker and glossy. Dusty: dull, with a grey-brown film on the
    // back. Snowy: white flakes resting on the back.
    float back = smoothstep(-0.2, 0.7, top);
    albedo *= 1.0 - 0.22 * uSkinWet;
    spec += 0.7 * uSkinWet;
    shin = mix(shin, 150.0, uSkinWet);
    float dust = uSkinDust * (0.55 + 0.45 * noise(uv * vec2(6.0, 14.0))) * (0.4 + 0.6 * back);
    albedo = mix(albedo, srgb(vec3(0.55, 0.48, 0.38)), dust * 0.55);
    spec *= 1.0 - 0.7 * dust;
    float flakes = smoothstep(0.45, 0.7, noise(uv * vec2(9.0, 22.0)) + uSkinSnow * 0.5 - 0.3) * back * uSkinSnow;
    albedo = mix(albedo, srgb(vec3(0.92, 0.94, 0.98)), flakes);
    spec = mix(spec, 0.2, flakes);
}

void eye(vec3 N, inout vec3 albedo, inout float shin, inout float spec)
{
    vec3 f = normalize(uEyeForward);
    vec3 u = normalize(uEyeUp - f * dot(uEyeUp, f));
    vec3 r = cross(f, u);
    float c = dot(N, f);
    float x = dot(N, r);
    float y = dot(N, u);

    vec3 col = srgb(vec3(0.07, 0.06, 0.03));
    if (c > 0.3) {
        float rays = 0.8 + 0.2 * sin(atan(y, x) * 22.0);
        vec3 iris = mix(srgb(uIris) * 0.7, srgb(uIris), smoothstep(0.3, 0.9, c));
        col = iris * rays;
        col *= smoothstep(0.30, 0.42, c) * 0.7 + 0.3;    // dark limbal ring
        // Vertical slit pupil.
        float w = 0.10 * sqrt(max(0.0, 1.0 - (y / 0.75) * (y / 0.75)));
        float pupil = 1.0 - smoothstep(w, w + 0.02, abs(x));
        col = mix(col, vec3(0.005), pupil * smoothstep(0.45, 0.6, c));
        // Cloudy, blue eyes before shedding.
        col = mix(col, srgb(vec3(0.38, 0.48, 0.62)), uShed * 0.55 * smoothstep(0.3, 0.5, c));
    }
    albedo = col;
    shin = 200.0;
    spec = 2.5;
}

void appleSkin(vec3 L, inout vec3 albedo, inout float shin, inout float spec, inout float ao)
{
    float h = clamp(L.z / 0.9, -1.0, 1.0);
    float ang = atan(L.y, L.x);
    float streak = noise(vec2(ang * 9.0, h * 2.5)) * 0.6 + fbm(vec2(ang * 3.0, h * 3.0)) * 0.4;
    vec3 col = mix(srgb(vec3(0.45, 0.02, 0.03)), srgb(vec3(0.85, 0.08, 0.05)), streak);
    float yellow = smoothstep(0.45, 0.95, h) * (0.5 + 0.5 * noise(vec2(ang * 4.0, 1.0)));
    col = mix(col, srgb(vec3(0.85, 0.66, 0.18)), yellow * 0.75);
    col = mix(col, srgb(vec3(0.80, 0.55, 0.15)), (1.0 - smoothstep(-0.98, -0.7, h)) * 0.6);
    // Lenticels: small pale dots.
    vec2 g = vec2(ang * 10.0, h * 9.0);
    vec2 id = floor(g);
    vec2 off = vec2(hash12(id), hash12(id + 7.3)) * 0.6 + 0.2;
    float dot_ = 1.0 - smoothstep(0.05, 0.09, length(fract(g) - off));
    col = mix(col, srgb(vec3(0.95, 0.85, 0.55)), dot_ * 0.5);
    albedo = col;
    shin = 70.0;
    spec = 0.7;
)GLSL"
R"GLSL(    ao *= mix(0.4, 1.0, (1.0 - smoothstep(0.75, 0.98, h)));
}

void groundSurface(vec3 P, inout vec3 albedo, inout vec3 N, inout float shin, inout float spec,
                   inout float ao)
{
    vec2 xy = P.xy;
    vec2 board = abs(xy) - uBoardHalf;
    bool inside = board.x < 0.0 && board.y < 0.0;
    float wallDist = inside ? -max(board.x, board.y) : max(board.x, board.y) - 0.35;

    float n1 = fbm(xy * 2.5);
    float n2 = noise(xy * 40.0);
    float n3 = noise(xy * vec2(90.0, 23.0));
    vec3 col;
    if (inside) {
        vec2 cell = floor(xy + uBoardHalf);
        float checker = mod(cell.x + cell.y, 2.0);
        col = mix(srgb(vec3(0.36, 0.53, 0.21)), srgb(vec3(0.31, 0.47, 0.18)), checker);
        col *= 0.82 + 0.3 * n1 + 0.08 * n2 + 0.06 * n3;
        col = mix(col, srgb(vec3(0.50, 0.52, 0.26)), smoothstep(0.55, 0.8, fbm(xy * 0.35)) * 0.35);
        // Faint grid between the cells.
        vec2 g = abs(fract(xy + uBoardHalf) - 0.5);
        float line = smoothstep(0.475, 0.5, max(g.x, g.y));
        col *= 1.0 - 0.22 * line;
        // Grass pressed down where the snake went: darker, a bit yellow.
        float crushed = trailAt(xy);
        col = mix(col, col * vec3(0.78, 0.74, 0.55), crushed * 0.6);
        // In the wet, the track is mud.
        col = mix(col, srgb(vec3(0.30, 0.24, 0.15)) * (0.8 + 0.4 * n2), smoothstep(0.3, 0.9, crushed) * uWet * 0.3);
        // Worn paths, where the snakes go often, game after game.
        float worn = smoothstep(0.1, 0.8, wornAt(xy) * (0.75 + 0.5 * n1));
        vec3 bare = mix(col * vec3(0.80, 0.74, 0.50), srgb(vec3(0.46, 0.38, 0.24)) * (0.85 + 0.3 * n2), 0.6);
        col = mix(col, bare, worn * 0.8);
    } else {
        float dirt = smoothstep(0.35, 0.75, fbm(xy * 0.3 + 3.0));
        vec3 meadow = srgb(vec3(0.30, 0.45, 0.16)) * (0.75 + 0.35 * n1 + 0.1 * n2);
        // Clover patches: little round leaves, white flowers in summer.
        float clover = smoothstep(0.62, 0.72, noise(xy * 0.55 + 20.0));
        if (clover > 0.0) {
            vec2 g = xy * 9.0;
            vec2 id = floor(g);
            vec2 f = fract(g) - 0.5;
            float leafs = 0.0;
            for (int k = 0; k < 3; ++k) {
                float a = float(k) * 2.094 + hash12(id) * 6.28;
                leafs = max(leafs, 1.0 - smoothstep(0.12, 0.17, length(f - vec2(cos(a), sin(a)) * 0.16)));
            }
            vec3 clov = mix(srgb(vec3(0.20, 0.38, 0.12)), srgb(vec3(0.28, 0.48, 0.17)), leafs * (0.5 + 0.5 * hash12(id + 1.0)));
            float bloom = step(0.985, hash12(id + 7.0)) * uSeason.y * (1.0 - smoothstep(0.1, 0.35, length(f)));
            clov = mix(clov, srgb(vec3(0.92, 0.90, 0.92)), bloom);
            meadow = mix(meadow, clov, clover * 0.55);
        }
        vec3 soil = srgb(vec3(0.42, 0.33, 0.22)) * (0.8 + 0.3 * n1 + 0.15 * n2);
        col = mix(meadow, soil, dirt * 0.8);
    }
    col = mix(col, seasonGrass(col), inside ? 0.45 : 1.0);
    // Gusts passing over the grass.
    float gust = windGust(xy) * uWindStrength;
    col = mix(col, col * 1.35 + srgb(vec3(0.06, 0.06, 0.02)), gust * (inside ? 0.25 : 0.5));
    // Grass bump.
    N = normalize(N + vec3(n2 - 0.5, n3 - 0.5, 0.0) * 0.25);
    ao *= mix(0.45, 1.0, smoothstep(0.0, 0.7, wallDist));
    albedo = col;
    shin = 8.0;
    spec = 0.04;
}

void stone(vec3 P, vec3 Ngeo, inout vec3 albedo, inout float shin, inout float spec, inout float ao)
{
    vec3 an = abs(Ngeo);
    vec2 bp = an.z > 0.5 ? P.xy : (an.x > an.y ? P.yz : P.xz);
    vec2 bs = vec2(0.42, 0.16);
    vec2 q = bp / bs;
    float row = floor(q.y);
    q.x += 0.5 * mod(row, 2.0);
    vec2 id = floor(q);
    vec2 f = fract(q);
    float e = min(min(f.x, 1.0 - f.x) * bs.x, min(f.y, 1.0 - f.y) * bs.y);
    float mortar = 1.0 - smoothstep(0.008, 0.02, e);
    vec3 col = srgb(vec3(0.60, 0.56, 0.50)) * (0.75 + 0.35 * hash12(id));
    col = mix(col, srgb(vec3(0.62, 0.52, 0.40)), hash12(id + 3.1) * 0.4);
    col *= 0.8 + 0.3 * fbm(bp * 9.0);
    // A bit of moss at the bottom.
    col = mix(col, mossTint(bp), (1.0 - smoothstep(0.0, 0.12, P.z)) * fbm(bp * 5.0) * 0.8);
    // Walls nobody brushes against grow moss, game after game.
    float mo = wallMossAt(P.xy);
    if (mo > 0.01) {
        float mossPatch = smoothstep(0.62, 0.45, fbm(bp * 2.3 + 7.0) - mo * 0.12) * (0.6 + 0.4 * smoothstep(-0.2, 0.8, Ngeo.z));
        col = mix(col, mossTint(bp) * (0.85 + 0.3 * fbm(bp * 11.0)), mossPatch * mo * 0.9);
    }
    col = mix(col, srgb(vec3(0.30, 0.28, 0.25)), mortar);
    albedo = col;
    ao *= 1.0 - 0.5 * mortar;
    shin = 12.0;
    spec = 0.08;
}

// Two directions along a surface facing mostly along N (an axis).
void surfaceAxes(vec3 N, out vec3 t1, out vec3 t2, out vec2 q, vec3 P)
{
    vec3 an = abs(N);
    if (an.z > max(an.x, an.y)) { t1 = vec3(1, 0, 0); t2 = vec3(0, 1, 0); q = P.xy; }
    else if (an.x > an.y)       { t1 = vec3(0, 1, 0); t2 = vec3(0, 0, 1); q = P.yz; }
    else                        { t1 = vec3(1, 0, 0); t2 = vec3(0, 0, 1); q = P.xz; }
}

// The walls between the levels of the 3D map: still cells (the snake crawls
// on them), but of rock, without grass.
void cliffCells(vec3 P, vec3 Ngeo, inout vec3 albedo, inout vec3 N, inout float shin, inout float spec,
                inout float ao)
{
    vec3 t1, t2;
    vec2 q;
    surfaceAxes(Ngeo, t1, t2, q, P);
    vec2 cq = vec2((abs(Ngeo.x) > 0.5 ? P.y + uBoardHalf.y : P.x + uBoardHalf.x), P.z);
    vec2 cell = floor(cq + 1e-3);
    float checker = mod(cell.x + cell.y, 2.0);
    float n1 = fbm(q * 2.2 + 11.0);
    float n2 = noise(q * 13.0);
    vec3 col = mix(srgb(vec3(0.56, 0.52, 0.45)), srgb(vec3(0.42, 0.39, 0.34)), checker);
    col *= 0.72 + 0.45 * n1 + 0.1 * n2;
    // Layers of the rock, and a few cracks.
    col *= 0.9 + 0.1 * sin(P.z * 11.0 + n1 * 5.0);
    float crack = (1.0 - smoothstep(0.0, 0.018, abs(noise(q * 3.1 + 4.0) - 0.5))) * smoothstep(0.55, 0.75, noise(q * 0.9 + 2.0));
    col *= 1.0 - 0.3 * crack;
    // A bit of colour: ochre stains.
    col = mix(col, srgb(vec3(0.58, 0.45, 0.28)), smoothstep(0.55, 0.85, fbm(q * 0.7)) * 0.35);
    // The grid between the cells.
    vec2 g = abs(fract(cq + 1e-3) - 0.5);
    float line = smoothstep(0.455, 0.5, max(g.x, g.y));
    col *= 1.0 - 0.38 * line;
    ao *= 1.0 - 0.3 * line - 0.25 * crack;
    // Rough, bumpy surface.
    float e = 0.02;
    float h0 = fbm(q * 6.0);
    float hx = fbm((q + vec2(e, 0.0)) * 6.0);
    float hy = fbm((q + vec2(0.0, e)) * 6.0);
    N = normalize(N - (t1 * (hx - h0) + t2 * (hy - h0)) / e * 0.05);
    albedo = col;
    shin = 14.0;
    spec = 0.10;
}

// Outside of the board: rough, raw rock.
void rawRock(vec3 P, vec3 Ngeo, inout vec3 albedo, inout vec3 N, inout float shin, inout float spec, inout float ao)
{
    vec3 t1, t2;
    vec2 q;
    surfaceAxes(Ngeo, t1, t2, q, P);
    float n1 = fbm(q * 1.3 + 3.0);
    float n2 = fbm(q * 5.0 + 9.0);
    float layer = 0.5 + 0.5 * sin(P.z * 6.0 + n1 * 7.0);
    vec3 col = mix(srgb(vec3(0.30, 0.27, 0.24)), srgb(vec3(0.52, 0.45, 0.36)), n1);
    col *= 0.6 + 0.5 * layer * (0.6 + 0.4 * n2);
    float crack = 0.0;
    col = mix(col, mossTint(q * 1.5), smoothstep(0.6, 0.85, n2) * smoothstep(0.4, 0.9, Ngeo.z + 0.5) * 0.5);
    ao *= 1.0 - 0.5 * crack;
    // Strong relief: ledges and bumps.
    float e = 0.03;
    float h0 = fbm(q * 2.5) + 0.4 * layer;
    float hx = fbm((q + vec2(e, 0.0)) * 2.5) + 0.4 * (0.5 + 0.5 * sin((P.z) * 6.0 + fbm((q + vec2(e, 0.0)) * 1.3 + 3.0) * 7.0));
    float hy = fbm((q + vec2(0.0, e)) * 2.5) + 0.4 * (0.5 + 0.5 * sin((P.z + (abs(t2.z) > 0.5 ? e : 0.0)) * 6.0 + fbm((q + vec2(0.0, e)) * 1.3 + 3.0) * 7.0));
    N = normalize(N - (t1 * (hx - h0) + t2 * (hy - h0)) / e * 0.18);
    albedo = col;
    shin = 8.0;
    spec = 0.06;
}

void rock(vec3 P, vec3 N, inout vec3 albedo, inout float shin, inout float spec)
{
    float n = fbm(P.xy * 4.0 + P.z * 3.0);
    vec3 col = srgb(vec3(0.42, 0.40, 0.37)) * (0.6 + 0.5 * n) * uColor;
    // Faint layers in the stone, and darker cracks.
    col *= 0.9 + 0.1 * sin(vLocalPos.z * 26.0 + n * 5.0);
    float crack = 1.0 - smoothstep(0.0, 0.025, abs(noise(P.xy * 3.0 + P.z * 2.0) - 0.5));
    col *= 1.0 - 0.35 * crack * smoothstep(0.4, 0.7, noise(P.yx * 1.3));
    // Moss on top: green, olive, brown and grey-green, several on one rock.
    col = mix(col, mossTint(P.xy * 4.0 + P.z * 2.0), smoothstep(0.55, 0.9, N.z) * smoothstep(0.4, 0.7, fbm(P.xy * 6.0)));
    albedo = col;
    shin = 10.0;
    spec = 0.06;
}

void gold(vec3 L, vec3 N, inout vec3 albedo, inout float shin, inout float spec)
{
    float h = clamp(L.z / 0.9, -1.0, 1.0);
    float ang = atan(L.y, L.x);
    float n = noise(vec2(ang * 6.0, h * 4.0));
    albedo = srgb(mix(vec3(0.80, 0.50, 0.06), vec3(0.98, 0.72, 0.18), n)) * 0.55;
    shin = 160.0;
    spec = 3.5;
}

void fur(vec3 L, inout vec3 albedo, inout vec3 N, inout float shin, inout float spec)
{
    float n = noise(L.xy * 60.0 + L.z * 37.0);
    albedo = srgb(uColor) * (0.8 + 0.35 * n);
    N = normalize(N + (vec3(noise(L.yz * 90.0), noise(L.zx * 90.0), 0.0) - 0.5) * 0.4);
    shin = 6.0;
    spec = 0.05;
}

// The farm animals and their fences: the mesh says which part it is (vUV.x),
// the part its colour. The coat may have patches (the cows), the wool is
// curly, the wood has a grain along the piece (vUV.y).
void farm(vec3 L, inout vec3 albedo, inout vec3 N, inout float shin, inout float spec)
{
    int part = int(vUV.x + 0.5);
    float n = noise(L.xy * 23.0 + L.z * 17.0);
    shin = 8.0;
    spec = 0.06;
    if (part == 0) {
        albedo = srgb(uColor);
        if (uHide.a > 0.0) {
            float p = noise(L.xy * 2.4 + L.z * 1.9 + uHide.a * 7.0) * 0.75 + noise(L.yz * 6.0 + uHide.a * 3.0) * 0.25;
            albedo = mix(albedo, srgb(uHide.rgb), smoothstep(0.5, 0.56, p));
        }
        albedo *= 0.9 + 0.2 * n;
    } else if (part == 1) {
        albedo = srgb(vec3(0.075, 0.06, 0.05)) * (0.85 + 0.3 * n);
        spec = 0.12;
        shin = 20.0;
    } else if (part == 2) {
        albedo = srgb(vec3(0.80, 0.56, 0.54)) * (0.9 + 0.15 * n);
        spec = 0.15;
        shin = 20.0;
    } else if (part == 3) {
        albedo = srgb(vec3(0.84, 0.78, 0.64));
        spec = 0.2;
        shin = 30.0;
    } else if (part == 4) {
        albedo = srgb(vec3(0.02));
        spec = 0.9;
        shin = 90.0;
    } else if (part == 5) {
        float c = noise(L.xy * 31.0 + L.z * 29.0);
        albedo = srgb(uColor) * (0.8 + 0.3 * c);
        N = normalize(N + (vec3(noise(L.yz * 40.0), noise(L.zx * 40.0), c) - 0.5) * 0.6);
        spec = 0.03;
    } else if (part == 6) {
        albedo = srgb(vec3(0.92, 0.90, 0.86));
    } else {
        float g = noise(vec2(vUV.y * 2.2, (L.x + L.y) * 11.0 + L.z * 13.0));
        albedo = srgb(uColor) * (0.7 + 0.45 * g) * (0.9 + 0.2 * noise(vec2(vUV.y * 0.4, 3.0)));
    }
}

void foliage(inout vec3 albedo, inout float shin, inout float spec, inout float ao)
{
    // Stylized: a few flat tones, darker inside and under the crown,
    // brighter on top, each clump a slightly different green.
    float h = vUV.x;
    vec3 dark = srgb(vec3(0.10, 0.28, 0.08));
    vec3 light = srgb(vec3(0.42, 0.62, 0.16));
    vec3 col = mix(dark, light, smoothstep(0.25, 1.0, h));
    col *= srgb(uColor);
    col = mix(col, col * vec3(1.15, 1.05, 0.7), vUV.y * 0.5);
    if (uFoliageKind == 0) {
        // Round trees follow the seasons: blossoms in spring, red and gold
        // in autumn, bare in winter.
        vec3 au = mix(srgb(vec3(0.85, 0.32, 0.06)), srgb(vec3(0.95, 0.72, 0.15)), vUV.y);
        au = mix(au, srgb(vec3(0.62, 0.12, 0.05)), step(0.8, vUV.y));
        au *= mix(0.5, 1.1, smoothstep(0.25, 1.0, h));
        vec3 wi = srgb(vec3(0.34, 0.29, 0.23)) * mix(0.6, 1.0, h);
        col = col * (uSeason.x + uSeason.y) + au * uSeason.z + wi * uSeason.w;
        float face = hash12(floor(vNormal.xy * 40.0) + floor(vLocalPos.z * 5.0) * 3.7);
        col = mix(col, srgb(vec3(1.0, 0.74, 0.84)), step(0.72, face) * uSeason.x);
)GLSL"
R"GLSL(        if (face < (uSeason.w - 0.3) * 1.2) discard;   // the crown thins out in winter
    } else {
        col *= 1.0 - 0.2 * uSeason.w;
    }
    albedo = col;
    ao *= mix(0.55, 1.0, smoothstep(0.3, 0.9, h));
    shin = 10.0;
    spec = 0.08;
}

void mushroomCap(vec3 L, inout vec3 albedo, inout float shin, inout float spec)
{
    vec3 n = normalize(L);
    if (n.z < 0.12) {
        // The gills underneath.
        float g = 0.5 + 0.5 * sin(atan(n.y, n.x) * 40.0);
        albedo = srgb(mix(vec3(0.86, 0.82, 0.72), vec3(0.72, 0.66, 0.56), g * 0.6));
        shin = 8.0;
        spec = 0.05;
        return;
    }
    vec3 col = srgb(mix(vec3(0.62, 0.04, 0.03), vec3(0.88, 0.14, 0.06), n.z));
    // White warts, scattered over the cap.
    float th = atan(n.y, n.x);
    float ph = acos(clamp(n.z, -1.0, 1.0));
    // Few, big warts with soft edges: small ones shimmer from afar.
    vec2 q = vec2(th * 1.3, ph * 4.2);
    vec2 id = floor(q);
    vec2 c = vec2(hash12(id), hash12(id + 4.3)) * 0.4 + 0.3;
    float r = 0.20 + 0.10 * hash12(id + 9.1);
    float dotMask = 1.0 - smoothstep(r - 0.10, r, length(fract(q) - c));
    dotMask *= step(0.25, hash12(id + 2.2));
    col = mix(col, srgb(vec3(0.96, 0.94, 0.88)), dotMask);
    albedo = col;
    shin = 60.0;
    spec = 0.45 * (1.0 - dotMask * 0.7);
}

void bark(vec3 L, inout vec3 albedo, inout float shin, inout float spec)
{
    float stripes = noise(vec2(atan(L.y, L.x) * 3.0, L.z * 14.0));
    albedo = mix(srgb(vec3(0.26, 0.17, 0.10)), srgb(vec3(0.42, 0.30, 0.18)), stripes);
    shin = 8.0;
    spec = 0.05;
}

// The pond in the meadow: a muddy, stony shore, then the water (lower in
// late summer and autumn), rippled by the wind and the rain, mirroring the
// sky and the trees like the puddles; frozen in winter.
vec3 pondSurface(vec3 col, vec3 P, float shadow)
{
    if (length(P.xy - uPond.xy) > uPond.z * 1.4 + 1.0) return col;
    float depth = pondDepth(P.xy);
    if (depth < -0.65) return col;
    float edge = 0.05 + 0.45 * uPond.w;
    float wetMud = smoothstep(-0.35, edge, depth);
    float gravel = smoothstep(0.55, 0.8, noise(P.xy * 23.0)) * (0.35 + 0.65 * smoothstep(-0.6, -0.3, depth)) * (1.0 - 0.5 * wetMud);
    vec3 mudAlbedo = mix(srgb(vec3(0.25, 0.19, 0.12)), srgb(vec3(0.40, 0.38, 0.34)), gravel * 0.8) * (1.0 - 0.4 * wetMud);
    mudAlbedo = mix(mudAlbedo, srgb(kSnow), uSnowCover * 0.85 * (1.0 - 0.7 * wetMud * (1.0 - uPondIce)));
    vec3 shore = lighting(mudAlbedo, vec3(0.0, 0.0, 1.0), P, 40.0, 0.06 + 0.4 * wetMud * (1.0 - uSnowCover), shadow, 1.0);
    col = mix(col, shore, smoothstep(-0.65, -0.3, depth));
    float water = smoothstep(edge, edge + 0.1, depth);
    if (water <= 0.0) return col;
    float deep = smoothstep(edge, edge + 1.3, depth);

    // Ripples: the wind on the water, the rain drops, now and then a ring.
    vec2 wq = P.xy * 2.1 + uWindScroll * 0.8;
    float n0 = noise(wq);
    vec2 slope = vec2(noise(wq + vec2(0.3, 0.0)) - n0, noise(wq + vec2(0.0, 0.3)) - n0) * (0.6 + 2.2 * uWindStrength);
    vec2 rq = P.xy * 0.8;
    vec2 id = floor(rq);
    float t = fract(uTime * 0.22 + hash12(id) * 5.0);
    vec2 rd = fract(rq) - 0.5 - (vec2(hash12(id + 2.3), hash12(id + 5.1)) - 0.5) * 0.4;
    float rr = length(rd);
    float ring = sin((rr - t * 0.45) * 45.0) * exp(-t * 4.0) * (1.0 - smoothstep(0.0, 0.07, abs(rr - t * 0.45)));
    slope += rd / max(rr, 1e-3) * ring * 0.3 + ripples(P.xy);
    vec3 Nw = normalize(vec3(slope * (1.0 - uPondIce), 1.0));

    vec3 V = normalize(uCameraPos - P);
    vec3 R = reflect(-V, Nw);
    vec3 sky = mix(uFogColor, uZenithColor, pow(clamp(R.z, 0.0, 1.0), 0.5)) * 0.8;
    if (uReflectionOn > 0.5) {
        vec2 suv = (gl_FragCoord.xy / uViewSize + Nw.xy * 0.03) * uPondReflScale;
        sky = mix(sky, srgb(texture(uReflection, suv).rgb) * 1.05, 0.85);
    }
    sky += uSunColor * pow(max(dot(R, normalize(uSunDir)), 0.0), 300.0) * 3.0 * shadow;
    // The bottom: mud by the shore, dark green deeper, browner in autumn.
    vec3 deepAlbedo = mix(srgb(vec3(0.05, 0.10, 0.08)), srgb(vec3(0.08, 0.06, 0.035)), uSeason.z * 0.6);
    vec3 bottom = lighting(mix(mudAlbedo * 0.6, deepAlbedo, deep), vec3(0.0, 0.0, 1.0), P, 10.0, 0.0, shadow, 1.0);
    float fresnel = 0.06 + 0.94 * pow(1.0 - max(dot(Nw, V), 0.0), 5.0);
    vec3 w = mix(bottom, sky, fresnel) + sky * 0.1;
    if (uPondIce > 0.0) {
        // Frozen: pale ice with white cracks, snow lying on it here and there.
        float crack = 1.0 - smoothstep(0.0, 0.03, abs(noise(P.xy * 2.5) - 0.5));
        crack = max(crack, 1.0 - smoothstep(0.0, 0.02, abs(noise(P.xy * 6.0 + 3.0) - 0.5)));
        vec3 iceAlbedo = mix(srgb(vec3(0.40, 0.53, 0.64)), srgb(vec3(0.92, 0.95, 1.0)), crack);
        iceAlbedo = mix(iceAlbedo, srgb(kSnow), uSnowCover * smoothstep(0.35, 0.65, noise(P.xy * 1.1 + 7.0)));
        vec3 ice = lighting(iceAlbedo, vec3(0.0, 0.0, 1.0), P, 90.0, 0.6, shadow, 1.0);
        ice = mix(ice, sky * 0.8, 0.2 + 0.3 * fresnel);
        w = mix(w, ice, uPondIce);
    }
    return mix(col, w, water);
}

// Relief (parallax occlusion) mapping on the brick walls and the rock
// faces: the view ray is followed into a height field, so that the mortar
// between the bricks, the cracks and the ledges of the rock keep their
// depth as the camera moves; the bricks get worn, rounded edges. A few
// steps, fading out with the distance; off on Low.
uniform int uRelief;    // steps (0: off)
float gReliefAO = 1.0;       // the deep parts are darker
float gReliefShadow = 1.0;   // ... and the relief shades itself from the sun

// 1: the face itself, 0: the deepest.
float reliefHeight(vec2 q)
{
    if (uMaterial == 8) {
        // Bricks (as in stone()): rounded, a little chipped, the mortar sunk.
        vec2 bs = vec2(0.42, 0.16);
        vec2 b = q / bs;
        float row = floor(b.y);
        b.x += 0.5 * mod(row, 2.0);
        vec2 id = floor(b);
        vec2 f = fract(b);
        float e = min(min(f.x, 1.0 - f.x) * bs.x, min(f.y, 1.0 - f.y) * bs.y);
        float r = 0.02 + 0.014 * hash12(id + 1.7);
        float x = clamp((e - 0.008) / r, 0.0, 1.0);
        float round_ = sqrt(1.0 - (1.0 - x) * (1.0 - x));
        // Worn: some corners and edges chipped away.
        float chip = noise(q * 38.0 + id * 7.0) * (1.0 - x);
        float face = 0.93 + 0.07 * hash12(id + 5.3);
        return max(0.18, round_ * face - 0.35 * chip);
    }
    if (uMaterial == 16) {
        // The cell walls of the 3D map: cracks, small ledges, the grid.
        // Cracks: broken into segments, tapering, and only here and there
        // (a single contour line reads as a pen stroke).
        float wob = noise(q * 11.0 + 9.0);
        float line = abs(noise(q * 3.1 + 4.0) - 0.5) + 0.05 * wob;
        float segment = smoothstep(0.45, 0.62, noise(q * 1.7 + 6.0));
        float crack = (1.0 - smoothstep(0.0, 0.035 + 0.02 * wob, line)) * segment
                    * smoothstep(0.62, 0.8, noise(q * 0.9 + 2.0));
        float bumps = noise(q * 6.0) * 0.5 + noise(q * 13.0) * 0.2;
        // Ledges: the rock slopes back, then a small step.
        float sl = fract(q.y * 1.5 + noise(q * vec2(1.2, 0.4)) * 0.5);
        float ledge = smoothstep(0.2, 0.9, sl) * (1.0 - smoothstep(0.9, 1.0, sl));
        vec2 g = abs(fract(q + 1e-3) - 0.5);
        float groove = smoothstep(0.44, 0.5, max(g.x, g.y));
        return clamp(0.75 + 0.25 * bumps - 0.45 * crack - 0.3 * ledge - 0.5 * groove, 0.0, 1.0);
    }
    // Raw rock: the layers (as in rawRock()) stand out as ledges, with
    // hollows between them.
    // Strata: irregular in thickness, bending, fading in and out along the
    // face (regular bands look like a layer cake).
    float n1 = noise(q * 1.3 + 3.0);
    float bend = noise(q * vec2(0.35, 0.9) + 7.0);
    float layer = 0.5 + 0.5 * sin(q.y * 7.5 + n1 * 5.0 + bend * 6.0 + 2.0 * noise(q * 0.6));
    float strength = smoothstep(0.35, 0.75, noise(q * vec2(0.45, 0.25) + 11.0));
    float strata = mix(0.6, smoothstep(0.2, 0.8, layer), strength);
    return clamp(0.2 + 0.45 * strata + 0.35 * noise(q * 4.0 + 1.7), 0.0, 1.0);
}

// Moves P along the face to where the view ray meets the relief; for the
// bricks, also bends the normal over their rounded edges.
vec3 reliefMap(vec3 P, vec3 Ngeo, inout vec3 N)
{
    float dist = length(uCameraPos - P);
    float fade = 1.0 - smoothstep(9.0, 16.0, dist);
    if (fade <= 0.0) return P;
    vec3 t1, t2;
    vec2 q;
    surfaceAxes(Ngeo, t1, t2, q, P);
    // (the brick pattern of stone() lies on the same axes)
    float depth = (uMaterial == 8 ? 0.035 : (uMaterial == 16 ? 0.06 : 0.07)) * fade;
    vec3 V = normalize(uCameraPos - P);
    vec3 n = normalize(Ngeo);
    float vn = max(dot(V, n), 0.25);
    vec2 shift = -vec2(dot(V, t1), dot(V, t2)) / vn * depth;   // along the face, for the full depth
    float stepSize = 1.0 / float(uRelief);
    float d = 0.0, prevD = 0.0;
    float gap = 1.0 - reliefHeight(q), prevGap = gap;
    for (int i = 0; i < 16; ++i) {
        if (i >= uRelief || d >= gap) break;
        prevD = d;
        prevGap = gap;
        d += stepSize;
        gap = 1.0 - reliefHeight(q + shift * d);
    }
    // Between the last two steps, where the ray crosses the surface.
    float a = gap - d, b = prevGap - prevD;
    float hit = d >= gap && abs(b - a) > 1e-5 ? mix(prevD, d, clamp(b / (b - a), 0.0, 1.0)) : min(d, gap);
    vec2 off = shift * hit;
    vec2 qh = q + off;
    // The normal from the slope of the height (the rounded edges of the
    // bricks, the sides of the cracks and ledges).
    float e = uMaterial == 8 ? 0.004 : 0.012;
    float h0 = reliefHeight(qh);
    float hx = reliefHeight(qh + vec2(e, 0.0));
    float hy = reliefHeight(qh + vec2(0.0, e));
    N = normalize(N - (t1 * (hx - h0) + t2 * (hy - h0)) / e * depth * 0.8);
    gReliefAO = mix(0.72, 1.0, h0) * fade + (1.0 - fade);
    // Towards the sun: does the relief stand in the way?
    vec3 L = normalize(uSunDir);
    float ln = dot(L, n);
    if (ln > 0.05) {
        vec2 toSun = vec2(dot(L, t1), dot(L, t2)) / ln * depth;
        float lit = 1.0;
        for (int i = 1; i <= 3; ++i) {
            float up = (1.0 - h0) * float(i) / 3.0;       // the ray climbs back to the face
            float above = reliefHeight(qh + toSun * up) - (h0 + up);
            lit = min(lit, 1.0 - smoothstep(0.0, 0.12, above));
        }
        gReliefShadow = mix(1.0, lit, fade);
    }
    return P + t1 * off.x + t2 * off.y - n * depth * hit;
}

void main()
{
    vec3 N = normalize(vNormal);
    vec3 Ngeo = N;
    vec3 P = vWorldPos;
    if (uRelief > 0 && (uMaterial == 8 || uMaterial == 16 || uMaterial == 17)) P = reliefMap(P, Ngeo, N);
    if (!gl_FrontFacing && (uMaterial == 5 || uMaterial == 0 || uMaterial == 11)) N = -N;

    vec3 albedo = srgb(uColor);
    float shin = 32.0;
    float spec = 0.25;
    float ao = 1.0;

    if (uMaterial == 1)      skin(vUV, false, albedo, N, shin, spec, ao);
    else if (uMaterial == 2) skin(vUV, true, albedo, N, shin, spec, ao);
    else if (uMaterial == 3) eye(N, albedo, shin, spec);
    else if (uMaterial == 4) {
        appleSkin(vLocalPos, albedo, shin, spec, ao);
        if (uRot > 0.0) {
            // Brown, wrinkled patches spreading over it.
            float patches = smoothstep(0.3, 0.7, noise(vLocalPos.xy * 7.0 + vLocalPos.z * 5.0) + uRot - 0.5);
            vec3 brown = srgb(vec3(0.30, 0.18, 0.07)) * (0.7 + 0.5 * noise(vLocalPos.yz * 20.0));
            albedo = mix(albedo, brown, patches * uRot);
            spec *= 1.0 - 0.85 * uRot;
            shin = mix(shin, 8.0, uRot);
        }
    }
    else if (uMaterial == 5) {
        float vein = 1.0 - smoothstep(0.0, 0.05, abs(vUV.y - 0.5));
        float side = 1.0 - smoothstep(0.0, 0.06, abs(fract(vUV.x * 6.0 - abs(vUV.y - 0.5) * 3.0) - 0.5) - 0.44);
        albedo = srgb(mix(vec3(0.22, 0.52, 0.10), vec3(0.55, 0.75, 0.25), max(vein, side * 0.4)));
        shin = 40.0;
        spec = 0.35;
    }
    else if (uMaterial == 6) {
)GLSL"
R"GLSL(        albedo = srgb(vec3(0.36, 0.23, 0.10)) * (0.8 + 0.3 * noise(vUV * vec2(4.0, 30.0)));
        shin = 10.0;
        spec = 0.1;
    }
    else if (uMaterial == 7) groundSurface(P, albedo, N, shin, spec, ao);
    else if (uMaterial == 8) stone(P, Ngeo, albedo, shin, spec, ao);
    else if (uMaterial == 9) rock(P, N, albedo, shin, spec);
    else if (uMaterial == 10) gold(vLocalPos, N, albedo, shin, spec);
    else if (uMaterial == 11) {
        // Shed skin: pale, papery, with the print of the scales.
        skin(vUV, false, albedo, N, shin, spec, ao);
        albedo = srgb(vec3(0.86, 0.84, 0.76)) * (0.75 + 0.35 * dot(albedo, vec3(0.6)));
        shin = 20.0;
        spec = 0.15;
    }
    else if (uMaterial == 12) fur(vLocalPos, albedo, N, shin, spec);
    else if (uMaterial == 13) foliage(albedo, shin, spec, ao);
    else if (uMaterial == 15) {
        rock(P, N, albedo, shin, spec);
        albedo *= 0.22;
    }
    else if (uMaterial == 14) bark(vLocalPos, albedo, shin, spec);
    else if (uMaterial == 16) cliffCells(P, Ngeo, albedo, N, shin, spec, ao);
    else if (uMaterial == 17) rawRock(P, Ngeo, albedo, N, shin, spec, ao);
    else if (uMaterial == 18) mushroomCap(vLocalPos, albedo, shin, spec);
    else if (uMaterial == 20) {
        farm(vLocalPos, albedo, N, shin, spec);
        // A little snow on the backs and the rails, wet in the rain.
        bool wood = vUV.x > 6.5;
        float sn = uSnowCover * smoothstep(0.45, 0.9, Ngeo.z)
                 * smoothstep(0.25, 0.6, noise(vLocalPos.xy * 6.0 + vLocalPos.z * 4.0) + uSnowCover * 0.4) * (wood ? 1.0 : 0.75);
        albedo *= 1.0 - (wood ? 0.3 : 0.2) * uWet * (1.0 - sn);
        spec += (wood ? 0.1 : 0.2) * uWet * smoothstep(0.3, 0.9, Ngeo.z) * (1.0 - sn);
        albedo = mix(albedo, srgb(kSnow), sn);
        spec = mix(spec, 0.3, sn);
    }
    else if (uMaterial == 19) {
        // Heaped snow: bright, a little uneven, sparkling here and there.
        float n = noise(P.xy * 7.0 + P.z * 5.0);
        albedo = srgb(kSnow) * (0.93 + 0.08 * n);
        N = normalize(N + (vec3(noise(P.yz * 23.0), noise(P.zx * 23.0), noise(P.xy * 23.0)) - 0.5) * 0.12);
        shin = 30.0;
        spec = 0.22 + 0.6 * step(0.985, hash12(floor(P.xy * 60.0) + floor(P.z * 60.0)));
        ao = mix(ao, 1.0, 0.5);
    }
    if (uMaterial == 0 && uGloss > 0.0) {
        spec += uGloss * 0.9;
        shin = mix(shin, 110.0, uGloss);
    }

    // Weather on the scenery: snow on what faces up, wet and shiny in the rain.
    if (uMaterial == 7 || uMaterial == 8 || uMaterial == 9 || uMaterial == 13 || uMaterial == 14
        || uMaterial == 16 || uMaterial == 17) {
        float sn = snowAmount(P, Ngeo);
        // On walls and cliffs: draped from the top, piled at the foot.
        if ((uMaterial == 8 || uMaterial == 16 || uMaterial == 17) && abs(Ngeo.z) < 0.5)
            sn = wallSnow(P, Ngeo, uMaterial != 8, 0.34);
        if (uMaterial == 8 || uMaterial == 9 || uMaterial == 16 || uMaterial == 17) {
            // Weathered stone: moss on the north side, lichen spots.
            float north = smoothstep(0.05, 0.8, Ngeo.y);
            float moss = north * smoothstep(0.45, 0.7, fbm(P.xy * 1.4 + P.z * 0.9 + 4.0));
            albedo = mix(albedo, mossTint(P.xy + P.z * 0.7), moss * 0.75);
            vec2 lq = (abs(Ngeo.x) > 0.5 ? P.yz : P.xz) * 6.0 + P.xy * (abs(Ngeo.z) > 0.5 ? 6.0 : 0.0);
            vec2 lid = floor(lq);
            vec2 lo = vec2(hash12(lid + 3.1), hash12(lid + 7.3)) * 0.5 + 0.25;
            float lichen = step(0.97, hash12(lid)) * (1.0 - smoothstep(0.05, 0.2, length(fract(lq) - lo)));
            albedo = mix(albedo, srgb(vec3(0.62, 0.62, 0.45)), lichen * 0.35);
            // In the rain: dark streaks running down, the foot darker still.
            if (uWet > 0.0 && abs(Ngeo.z) < 0.5) {
                float along = abs(Ngeo.x) > 0.5 ? P.y : P.x;
                float streak = smoothstep(0.5, 0.75, noise(vec2(along * 7.0, P.z * 0.5 + uTime * 0.15 * uRain)));
                float foot = 1.0 - smoothstep(0.0, 0.25, fract(P.z + 1e-3));
                albedo *= 1.0 - uWet * (0.32 * streak + 0.25 * foot);
            }
        }
        if (uMaterial == 7 && abs(P.x) < uBoardHalf.x && abs(P.y) < uBoardHalf.y) {
            // A thin layer on the board, so that the cells stay visible,
            // and the snake leaves tracks in it.
            sn *= 0.38 * (1.0 - 0.9 * trailAt(P.xy));
            // The wind piles the snow up against the walls it blows towards.
            vec2 dEdge = uBoardHalf - abs(P.xy);
            vec2 out_ = sign(P.xy);
            float drift = max(max(0.0, dot(uWindDir, vec2(out_.x, 0.0))) * (1.0 - smoothstep(0.0, 1.8, dEdge.x)),
                              max(0.0, dot(uWindDir, vec2(0.0, out_.y))) * (1.0 - smoothstep(0.0, 1.8, dEdge.y)));
            drift *= 0.7 + 0.3 * noise(P.xy * 1.3);
            sn = max(sn, smoothstep(0.1, 0.6, drift * uSnowCover * 1.3) * (1.0 - 0.9 * trailAt(P.xy)));
        }
        if (uMaterial == 14) sn *= 0.5;
        float w = uWet * (1.0 - sn);
        if (uMaterial == 9 || uMaterial == 17 || uMaterial == 8) {
            // Wet stone: a little darker, with a thin sheen (not a mirror).
            albedo *= 1.0 - 0.25 * w;
            spec += w * 0.22 * smoothstep(0.2, 0.9, Ngeo.z);
            shin = mix(shin, 45.0, w * 0.7);
        } else if (uMaterial == 7) {
            // Wet ground: darker, with a soft sheen (no glitter on the grass).
            albedo *= 1.0 - 0.35 * w;
            spec += w * 0.25 * smoothstep(0.3, 0.9, Ngeo.z);
            shin = mix(shin, 40.0, w * 0.8);
            N = normalize(mix(N, Ngeo, w * 0.7));
        } else if (uMaterial != 13) {
            albedo *= 1.0 - 0.4 * w;
            spec += w * 0.8 * smoothstep(0.3, 0.9, Ngeo.z);
            shin = mix(shin, 120.0, w * smoothstep(0.3, 0.9, Ngeo.z));
        } else {
            albedo *= 1.0 - 0.15 * w;
            spec += w * 0.2;
        }
        albedo = mix(albedo, srgb(kSnow), sn);
        shin = mix(shin, 25.0, sn);
        spec = mix(spec, 0.3, sn);
        ao = mix(ao, 1.0, sn * 0.5);
        // Frost on clear cold nights: a fine white sparkle.
        float fr = uFrost * smoothstep(0.3, 0.8, Ngeo.z) * (0.6 + 0.4 * noise(P.xy * 23.0)) * (1.0 - sn);
        if (uMaterial == 13) fr *= 0.6;
        albedo = mix(albedo, srgb(kFrost), fr * 0.6);
        spec += fr * 0.5;
        shin = mix(shin, 80.0, fr);
#ifdef FX_WATER
        // Frost crystals spreading over the stones on cold clear nights.
        if (uFrostGrow > 0.0 && (uMaterial == 8 || uMaterial == 9 || uMaterial == 16 || uMaterial == 17)) {
            vec3 ft1, ft2;
            vec2 fq;
            surfaceAxes(Ngeo, ft1, ft2, fq, P);
            fq *= 1.7;
            vec2 fpx = fwidth(fq);
            float grow = clamp(uFrostGrow * 1.4 - 0.4 * noise(fq * 0.21 + 3.0), 0.0, 1.0);
            float fern = frostFern(fq, grow, fpx.x + fpx.y) * (1.0 - sn);
            albedo = mix(albedo, srgb(kFrost) * 1.12, max(fern * 0.85, 0.12 * grow * (1.0 - sn)));
            float glint = step(0.93, hash12(floor(fq * 37.0))) * fern;
            spec += fern * 0.35 + glint * 1.5;
            shin = mix(shin, 90.0, fern);
        }
#endif
    }

    // Puddles: flat water reflecting the sky, rippled by the rain.
    float puddle = 0.0;
    if (uMaterial == 7) {
        bool onBoard = abs(P.x) < uBoardHalf.x && abs(P.y) < uBoardHalf.y;
        puddle = puddleAt(P.xy) * (onBoard && P.z > 0.5 ? 0.0 : 1.0) * (1.0 - snowAmount(P, Ngeo));
#ifdef FX_WATER
        // On the upper levels: where the waterfalls come from.
        if (uFallCount > 0 && onBoard && Ngeo.z > 0.9) puddle = max(puddle, fallPool(P));
#endif
        albedo *= 1.0 - 0.65 * puddle;
        spec *= 1.0 - puddle;
    }

#ifdef FX_WATER
    vec2 frostPx = fwidth(P.xy) * 2.2;
#endif
    float shadow = uReceiveShadow != 0 ? shadowAt(P, Ngeo) : 1.0;
    shadow *= cloudShadow(P);
    shadow *= gReliefShadow;
    ao *= gReliefAO;
    // Winter mornings: the frost lingers where the sun does not reach yet.
    if (uShadeFrost > 0.0 && (uMaterial == 7 || uMaterial == 8 || uMaterial == 9 || uMaterial == 16 || uMaterial == 17)) {
        float fr = uShadeFrost * (1.0 - shadow) * smoothstep(0.3, 0.8, Ngeo.z) * (0.6 + 0.4 * noise(P.xy * 23.0));
        albedo = mix(albedo, srgb(kFrost) * 0.8, fr * 0.28);
        spec += fr * 0.15;
    }
    vec3 col = lighting(albedo, N, P, shin, spec, shadow, ao);
    // Thin things glow when the sun is behind them: the snake's skin,
    // leaves, the animals' ears.
    if (uMaterial == 1 || uMaterial == 2 || uMaterial == 5 || uMaterial == 13 || uMaterial == 12) {
        vec3 Vt = normalize(uCameraPos - P);
        vec3 Lt = normalize(uSunDir);
        float back = pow(max(dot(-Vt, Lt), 0.0), 3.0) + 0.35 * pow(1.0 - max(dot(N, Vt), 0.0), 3.0) * max(dot(-N, Lt), 0.0);
        float thin = uMaterial == 13 || uMaterial == 5 ? 0.45 : (uMaterial == 12 ? 0.15 : 0.25);
        col += albedo * uSunColor * back * thin * shadow;
    }
    if (puddle > 0.01) {
        vec3 V = normalize(uCameraPos - P);
#ifdef FX_WATER
        // Frosty nights: a skin of ice grows in from the edges.
        float skin = uFrostGrow > 0.0 ? 1.0 - smoothstep(-0.18 + 1.35 * uFrostGrow - 0.08, -0.18 + 1.35 * uFrostGrow,
                                                         puddleDepth(P.xy) + 0.12 * noise(P.xy * 9.0)) : 0.0;
        float iceAll = max(uIce, skin);
        vec3 rings = rainRings(P.xy) * (1.0 - iceAll);
#else
        float iceAll = uIce;
        vec3 rings = vec3(0.0);
#endif
        vec3 Nw = normalize(vec3((ripples(P.xy) + rings.xy) * (1.0 - iceAll), 1.0));
        vec3 R = reflect(-V, Nw);
        vec3 sky = mix(uFogColor, uZenithColor, pow(clamp(R.z, 0.0, 1.0), 0.5)) * 0.8;
        // The trees, the snake, the sky, mirrored in the water (rippled).
        if (uReflectionOn > 0.5) {
            vec2 suv = gl_FragCoord.xy / uViewSize + Nw.xy * 0.03;
            vec3 seen = srgb(texture(uReflection, suv).rgb) * 1.05;
            sky = mix(sky, seen, 0.85);
        }
        sky += uSunColor * pow(max(dot(R, normalize(uSunDir)), 0.0), 300.0) * 3.0 * shadow;
        // Water is dark seen from above, a mirror at grazing angles.
        float fresnel = 0.08 + 0.92 * pow(1.0 - max(dot(Nw, V), 0.0), 5.0);
        vec3 water = mix(col, sky, fresnel);
        water += sky * 0.12;
        // The crests of the rain rings catch the light.
        water += (sky * 0.5 + uFogColor * 0.15) * rings.z;
        if (iceAll > 0.0) {
            // Frozen: pale, glossy ice with white cracks.
            float crack = 1.0 - smoothstep(0.0, 0.03, abs(noise(P.xy * 3.0) - 0.5));
            crack = max(crack, 1.0 - smoothstep(0.0, 0.02, abs(noise(P.xy * 7.0 + 3.0) - 0.5)));
#ifdef FX_WATER
            crack = max(crack, iceCracks(P.xy));
#endif
            vec3 iceAlbedo = mix(srgb(vec3(0.42, 0.55, 0.66)), srgb(vec3(0.92, 0.95, 1.0)), crack);
#ifdef FX_WATER
            // Bubbles trapped in it, and frost feathers on top.
            iceAlbedo = mix(iceAlbedo, srgb(vec3(0.90, 0.94, 0.99)), iceBubbles(P.xy, V) * 0.9);
            float fern = uFrostGrow > 0.0 ? frostFern(P.xy * 2.2, uFrostGrow, frostPx.x + frostPx.y) : 0.0;
            iceAlbedo = mix(iceAlbedo, srgb(kFrost) * 1.12, fern * 0.85);
#endif
            vec3 ice = lighting(iceAlbedo, vec3(0.0, 0.0, 1.0), P, 90.0, 0.6, shadow, 1.0);
            ice = mix(ice, sky * 0.8, 0.25 + 0.35 * fresnel);
            water = mix(water, ice, iceAll);
        }
        col = mix(col, water, puddle);
    }
    if (uMaterial == 7 && uPond.z > 0.0) col = pondSurface(col, P, shadow);
    if (uMaterial == 15) {
        // Embers glowing in the cracks of a rock struck by lightning.
        float crack = smoothstep(0.62, 0.72, noise(vLocalPos.xy * 6.0 + vLocalPos.z * 4.0));
        col += srgb(vec3(1.0, 0.35, 0.05)) * crack * uColor.r * 4.0;
    }
    if (uMaterial == 3) {
)GLSL"
R"GLSL(        // Eyeshine at night.
        vec3 V = normalize(uCameraPos - P);
        col += vec3(0.9, 0.8, 0.45) * uNight * 0.5 * pow(max(dot(N, V), 0.0), 6.0);
    }

    if (uMaterial == 1 || uMaterial == 2) {
        vec3 V = normalize(uCameraPos - P);
        float fresh = 1.0 - uShed;
        // Iridescent rim, like a real snake skin.
        float rim = pow(1.0 - max(dot(N, V), 0.0), 3.0);
        col += mix(vec3(0.10, 0.25, 0.35), vec3(0.30, 0.15, 0.40), 0.5 + 0.5 * sin(vUV.x * 3.0)) * rim * 0.35 * fresh;
        // Shimmer: each scale catches the sun at its own angle, with the
        // colours of a thin film (rainbow sheen).
        vec2 id = floor(gScaleUV * vec2(10.0, 24.0));
        float tilt = hash12(id + 17.0);
        vec3 Ns = normalize(N + (vec3(hash12(id), hash12(id + 5.0), 0.0) - 0.5) * 0.3);
        float glint = pow(max(dot(Ns, normalize(normalize(uSunDir) + V)), 0.0), 120.0);
        vec3 film = 0.5 + 0.5 * cos(6.2831 * (vec3(0.0, 0.33, 0.67) + (1.0 - dot(N, V)) * 1.6 + tilt * 0.5 + uTime * 0.05));
        col += film * glint * shadow * 0.6 * fresh * step(0.7, tilt);
    }
    if (uMaterial == 13) {
        // Sunlight through the leaves, and a soft sky light from above.
        vec3 V = normalize(uCameraPos - P);
        vec3 L = normalize(uSunDir);
        col += albedo * uSunColor * 0.35 * max(dot(-N, L), 0.0) * shadow;
        col += albedo * uSunColor * 0.25 * pow(max(dot(-V, L), 0.0), 4.0) * shadow;
    }
    if (uMaterial == 10) {
        // Golden apple: coloured metal reflections and a slow glow.
        vec3 V = normalize(uCameraPos - P);
        vec3 R = reflect(-V, N);
        vec3 env = mix(uGroundColor * 2.0, uSkyColor * 2.5, R.z * 0.5 + 0.5);
        vec3 goldTint = srgb(vec3(1.0, 0.66, 0.12));
        col += env * goldTint * 0.9;
        col += goldTint * (0.12 + 0.08 * sin(uTime * 5.0)) + goldTint * uNight * 1.2;
    }

    col += uEmissive;
    col = mix(col, vec3(3.0, 0.5, 0.25), uFlash);
#ifdef FX_FOG
    // Fog banks: per pixel on the ground, the levels and the walls (big
    // faces), from the vertices on everything else.
    gFogBankPixel = uMaterial == 7 || uMaterial == 8 || uMaterial == 16 || uMaterial == 17 || uMaterial == 19;
    if (!gFogBankPixel) col = mix(col, vFogBank.rgb, vFogBank.a);
#endif
    col = applyFog(col, P);
    fragColor = vec4(tonemap(col) * uAlpha, uAlpha);
}
)GLSL";

const char* const kSkyFragmentBody = R"GLSL(
in vec2 vNdc;
out vec4 fragColor;
uniform mat4 uInvViewProj;
uniform vec3 uMoonDir;
uniform float uMoonPhase;     // 0 new .. 0.5 full .. 1 new
uniform float uAurora;        // 0..1: northern lights (winter nights)
uniform vec3 uMeteorA;        // a shooting star: from (tail) ...
uniform vec3 uMeteorB;        // ... to (head)
uniform float uMeteor;        // 0..1 brightness

void main()
{
    vec4 p = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    vec3 dir = normalize(p.xyz / p.w - uCameraPos);
    float z = dir.z;
    vec4 lowClouds = uCloudTexOn > 0.5 ? textureLod(uCloudTex, vNdc * 0.5 + 0.5, 0.0) : vec4(0.0);

    vec3 col = mix(uFogColor, uZenithColor, pow(clamp(z, 0.0, 1.0), 0.55));
    col = mix(col, uFogColor * 0.8, (1.0 - smoothstep(-0.3, 0.0, z)));
    // The glow of a town, low on the horizon at night.
    if (uTownGlow.r > 0.0) col += townGlowAt(dir) * 0.8 * exp(-max(z, 0.0) * 10.0) * smoothstep(-0.3, 0.0, z);

    // Clouds on a virtual plane.
    if (z > 0.0) {
        vec2 uv = dir.xy / (z + 0.12) * 1.3 + uCloudOffset;
        float c = smoothstep(0.45 - 0.42 * uClouds, 0.85 - 0.3 * uClouds, fbm(uv * 0.8));
        float fade = smoothstep(0.0, 0.25, z);
        // Grey, heavy clouds in bad weather, darker underneath.
        vec3 cloud = mix(vec3(1.05, 1.03, 1.0) * 1.1, vec3(0.55, 0.58, 0.62) * (0.8 + 0.3 * fbm(uv * 2.0)), uClouds);
        // At night the clouds are dark (a little moonlit).
        cloud = mix(cloud, cloud * 0.06 + vec3(0.015, 0.02, 0.04), uNight);
        // The base of the clouds lit by the town.
        if (uTownGlow.r > 0.0) cloud += townGlowAt(dir) * 0.5 * exp(-z * 3.0);
        col = mix(col, cloud, c * mix(0.75, 0.95, uClouds) * fade);
    }

    // Stars and the moon at night.
    if (uNight > 0.01 && z > 0.0) {
        vec3 sd = dir * 220.0;
        vec3 id = floor(sd);
        float h = hash12(id.xy + id.z * 17.0);
        float star = step(0.985, h) * (1.0 - smoothstep(0.0, 0.5, length(fract(sd) - 0.5)));
        star *= 0.6 + 0.4 * sin(uTime * (2.0 + h * 5.0) + h * 40.0);
        col += vec3(0.9, 0.95, 1.0) * star * uNight * (1.0 - uClouds) * smoothstep(0.0, 0.2, z) * 1.5;
    }
    // Northern lights: green curtains with a purple top, in the north.
    if (uAurora > 0.01 && z > 0.02) {
        float az = atan(dir.x, dir.y);
        float north = smoothstep(0.1, 0.6, dir.y / max(length(dir.xy), 1e-3));
        float curtain = noise(vec2(az * 6.0 + uTime * 0.05, 0.0)) * 0.7 + noise(vec2(az * 17.0 - uTime * 0.08, 3.0)) * 0.3;
        float band = smoothstep(0.03, 0.12, z) * (1.0 - smoothstep(0.18, 0.55, z - curtain * 0.15));
        float rays = 0.6 + 0.4 * noise(vec2(az * 60.0, uTime * 0.3));
        vec3 aur = mix(vec3(0.15, 1.0, 0.45), vec3(0.65, 0.25, 0.9), smoothstep(0.15, 0.45, z));
        col += aur * band * curtain * rays * north * uAurora * uNight * (1.0 - uClouds) * 0.9;
    }
    // A shooting star.
    if (uMeteor > 0.0) {
        vec3 ab = uMeteorB - uMeteorA;
        float t = clamp(dot(dir - uMeteorA, ab) / max(dot(ab, ab), 1e-6), 0.0, 1.0);
        float d = length(dir - (uMeteorA + ab * t));
        col += vec3(1.0, 0.95, 0.85) * (1.0 - smoothstep(0.0, 0.0025, d)) * t * t * uMeteor * 3.0;
    }
    {
        vec3 mdir = normalize(uMoonDir);
        float md = dot(dir, mdir);
        float moon = smoothstep(0.9992, 0.9995, md) * (0.8 + 0.2 * noise(dir.xy * 500.0));
        // Its phase: the lit part of the disc.
        vec3 T = normalize(cross(mdir, abs(mdir.z) < 0.99 ? vec3(0, 0, 1) : vec3(1, 0, 0)));
        vec3 B = cross(T, mdir);
        vec2 q = vec2(dot(dir, T), dot(dir, B)) / 0.034;
        vec3 n = vec3(q, sqrt(max(0.0, 1.0 - dot(q, q))));
        float ph = uMoonPhase * 6.2831;
        float lit = smoothstep(-0.08, 0.08, dot(n, vec3(sin(ph), 0.0, -cos(ph))));
        moon *= 0.06 + 0.94 * lit;
        col += vec3(0.85, 0.88, 0.95) * moon * uNight * (1.0 - 0.85 * uClouds) * 2.0;
        col += vec3(0.25, 0.3, 0.45) * pow(max(md, 0.0), 300.0) * uNight * 0.5;
    }
    col += rainbowColor(dir) * smoothstep(0.0, 0.04, z);

    // Sun, hidden by the clouds.
    float s = max(dot(dir, normalize(uSunDir)), 0.0);
    col += uSunColor * (pow(s, 900.0) * 6.0 + pow(s, 12.0) * 0.12) * (1.0 - 0.9 * uClouds);
    col = col * (1.0 - lowClouds.w) + lowClouds.rgb;
    fragColor = vec4(tonemap(col), 1.0);
}
)GLSL";

// ---------------------------------------------------------------------------
// Grass blades, instanced. Each blade is a strip of 7 vertices built from
// gl_VertexID; the instance gives its place, height and look.
// ---------------------------------------------------------------------------

const char* const kGrassVertexBody = R"GLSL(
in vec4 aBlade;     // x, y, facing angle, height
in vec4 aBlade2;    // width, natural lean, random seed, inside the board (1) or not (0)

uniform mat4 uViewProj;
uniform sampler2D uTrail;

out vec3 vWorldPos;
out vec3 vNormal;
out float vT;
out float vSeed;
out float vBoard;
out float vBend;
out vec4 vFogBank;   // the fog banks in front of it (per vertex: the blades are small)

void main()
{
    int seg = gl_VertexID / 2;
    float side = (gl_VertexID % 2 == 0) ? -1.0 : 1.0;
    if (gl_VertexID >= 6) { seg = 3; side = 0.0; }
    float t = float(seg) / 3.0;

    vec2 base = aBlade.xy;
    float h = aBlade.w;
    float level = max(aBlade2.w - 1.0, 0.0);   // the board's blades stand at the level of their cell
    float seed = aBlade2.z;
    vec2 facing = vec2(cos(aBlade.z), sin(aBlade.z));
    vec2 across = vec2(-facing.y, facing.x);

    // Pressed down where the snake went.
    vec2 tc = (base + uBoardHalf) / (2.0 * uBoardHalf);
    float crushed = 0.0;
    if (tc.x > 0.0 && tc.y > 0.0 && tc.x < 1.0 && tc.y < 1.0) crushed = textureLod(uTrail, tc, 0.0).r;
    h *= 1.0 - 0.75 * crushed;
    // Buried under the snow, drowned in the puddles.
    h *= 1.0 - 0.85 * uSnowCover;
    h *= 1.0 - puddleAt(base);
    h *= 1.0 - pondCover(base);
    h *= 1.0 - 0.6 * wornAt(base);   // worn paths: short grass

    // Wind: waves travelling with the gusts, a gentle idle sway, and a quick
    // flutter of the tips in strong wind.
    float gust = windGust(base);
    float w = uWindStrength * (0.3 + 1.2 * gust);
    float sway = (0.08 + 0.25 * uWindStrength) * sin(uTime * (1.3 + seed) + seed * 40.0 + dot(base, vec2(0.6, 0.35)));
    float flutter = 0.25 * uWindStrength * sin(uTime * (7.0 + 5.0 * seed) + seed * 60.0);
    vec2 bend = facing * aBlade2.y + uWindDir * (w * 1.6 + flutter) + across * sway + facing * crushed * 1.4;
    float amount = min(length(bend), 1.45);
    vBend = clamp(w * 1.2, 0.0, 1.0);
    vec2 bendDir = bend / max(length(bend), 1e-4);

    // A blade keeps (roughly) its length while it bends.
    float a = amount * t;
    vec2 off = bendDir * h * sin(a) * t * 0.9;
    // Standing back up after the snake: a little shiver.
    off += across * sin(uTime * 24.0 + seed * 30.0) * crushed * (1.0 - crushed) * 0.25 * h * t;
    float z = h * t * cos(a * 0.8);
    float width = aBlade2.x * (1.0 - 0.85 * t);
    vec3 p = vec3(base + off + across * side * width * 0.5, z + level);

    vec3 tangent = normalize(vec3(bendDir * sin(a + 0.01), cos(a * 0.8)));
    vec3 n = normalize(cross(vec3(across, 0.0), tangent));
    vNormal = n;   // the blade's own normal: both faces are lit in the fragment shader
    vWorldPos = p;
    vT = t;
    vSeed = seed;
    vBoard = aBlade2.w > 0.5 ? 1.0 : 0.0;
    vFogBank = fogBankAt(p, 1);
    gl_Position = uViewProj * vec4(p, 1.0);
}
)GLSL";

const char* const kGrassFragmentBody = R"GLSL(
in vec3 vWorldPos;
in vec3 vNormal;
in float vT;
in float vSeed;
in float vBoard;
in float vBend;
in vec4 vFogBank;
out vec4 fragColor;

void main()
{
    vec3 P = vWorldPos;
    vec3 V = normalize(uCameraPos - P);
    // Two-sided blade: the face seen by the camera, tilted up a lot (seen
    // from above, grass is lit like the ground it covers).
    vec3 n = normalize(vNormal);
    if (dot(n, V) < 0.0) n = -n;
    vec3 N = normalize(mix(n, vec3(0.0, 0.0, 1.0), 0.6));

    vec2 xy = P.xy;
    vec3 col;
    if (vBoard > 0.5) {
        vec2 cell = floor(xy + uBoardHalf);
        float checker = mod(cell.x + cell.y, 2.0);
        col = mix(srgb(vec3(0.40, 0.58, 0.22)), srgb(vec3(0.34, 0.51, 0.19)), checker);
        col *= 0.85 + 0.25 * fbm(xy * 2.5);
        col = mix(col, col * vec3(0.85, 0.80, 0.55), trailAt(xy) * 0.6);
    } else {
        float dirt = smoothstep(0.35, 0.75, fbm(xy * 0.3 + 3.0));
        vec3 green = srgb(vec3(0.33, 0.50, 0.16)) * (0.8 + 0.4 * fbm(xy * 2.5));
        vec3 dry = srgb(vec3(0.62, 0.55, 0.30));
        col = mix(green, dry, dirt * 0.8);
    }
    col = mix(col, seasonGrass(col), vBoard > 0.5 ? 0.45 : 1.0);
    col *= 0.85 + 0.3 * vSeed;
    col *= 1.0 - 0.25 * uWet;
    // Wild flowers in the meadow, in spring and summer.
    if (vBoard < 0.5 && vSeed > 0.955 && vT > 0.7) {
        float k = fract(vSeed * 97.0);
        // (dandelions: yellow in spring, white puffs of seeds in summer)
        vec3 dandelion = mix(srgb(vec3(1.0, 0.85, 0.15)), srgb(vec3(0.97, 0.97, 0.95)), smoothstep(0.3, 0.9, uSeason.y));
        vec3 flower = k < 0.4 ? dandelion : (k < 0.7 ? srgb(vec3(0.95, 0.95, 0.95)) : srgb(vec3(0.65, 0.35, 0.85)));
        // (they close at night)
        col = mix(col, flower, (uSeason.x + 0.6 * uSeason.y) * (1.0 - 0.8 * uNight));
    }
    // Bent blades show their paler side: the gusts are seen as waves of
    // light rolling over the grass.
    col = mix(col, col * 1.5 + srgb(vec3(0.10, 0.10, 0.03)), vBend * 0.6);
    // Darker at the root, lighter at the tip.
    col *= mix(0.55, 1.15, vT);

    // Snowy tips.
    col = mix(col, srgb(kFrost), uFrost * 0.6 * vT);
    float snowy = vBoard > 0.5 ? 0.4 : 0.95;
    col = mix(col, srgb(kSnow), uSnowCover * snowy * mix(0.75, 1.0, vT));
    float shadow = shadowAt(P, vec3(0.0, 0.0, 1.0)) * cloudShadow(P);
    vec3 c = lighting(col, N, P, 12.0, 0.12 + 0.12 * uWet, shadow, mix(0.5, 1.0, vT));
    // Sunlight through the blades: from behind the blade, and towards the
    // camera when looking against the sun.
    vec3 L = normalize(uSunDir);
    c += col * uSunColor * 0.35 * max(dot(-n, L), 0.0) * shadow;
    c += col * uSunColor * 0.35 * pow(max(dot(-V, L), 0.0), 3.0) * shadow * vT;
    c = mix(c, vFogBank.rgb, vFogBank.a);
    c = applyFog(c, P);
    fragColor = vec4(tonemap(c), 1.0);
}
)GLSL";

std::string g_grassVertex;
std::string g_grassFragment;

// ---------------------------------------------------------------------------
// Post-processing: bloom (a chain of blurred, smaller copies of the bright
// parts of the image) and depth of field (a gather blur driven by the depth).
// ---------------------------------------------------------------------------

const char* const kPostVertexSrc = R"GLSL(#version 330 core
out vec2 vUV;
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;
    vUV = p * 0.5 + 0.5;
    gl_Position = vec4(p, 0.0, 1.0);
}
)GLSL";

const char* const kDownsampleSrc = R"GLSL(#version 330 core
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uSrc;
uniform vec2 uTexel;       // of the source
uniform int uFirst;        // first pass: keep only the bright parts
uniform float uThreshold;

vec3 bright(vec3 c)
{
    float l = max(c.r, max(c.g, c.b));
    float k = clamp(l - uThreshold + 0.15, 0.0, 0.3);
    float soft = k * k / 1.2;
    float w = max(soft, l - uThreshold) / max(l, 1e-4);
    // Soften lonely bright pixels (they would flicker).
    return c * w / (1.0 + l);
}

void main()
{
    vec3 a = texture(uSrc, vUV + uTexel * vec2(-1.0, -1.0)).rgb;
    vec3 b = texture(uSrc, vUV + uTexel * vec2( 1.0, -1.0)).rgb;
    vec3 c = texture(uSrc, vUV + uTexel * vec2(-1.0,  1.0)).rgb;
    vec3 d = texture(uSrc, vUV + uTexel * vec2( 1.0,  1.0)).rgb;
    if (uFirst != 0) {
        a = bright(a); b = bright(b); c = bright(c); d = bright(d);
    }
    fragColor = vec4((a + b + c + d) * 0.25, 1.0);
}
)GLSL";

const char* const kUpsampleSrc = R"GLSL(#version 330 core
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uSrc;
uniform vec2 uTexel;       // of the source
void main()
{
    // 3x3 tent filter.
    vec3 s = texture(uSrc, vUV).rgb * 4.0;
    s += (texture(uSrc, vUV + vec2(uTexel.x, 0.0)).rgb + texture(uSrc, vUV - vec2(uTexel.x, 0.0)).rgb
        + texture(uSrc, vUV + vec2(0.0, uTexel.y)).rgb + texture(uSrc, vUV - vec2(0.0, uTexel.y)).rgb) * 2.0;
    s += texture(uSrc, vUV + uTexel).rgb + texture(uSrc, vUV - uTexel).rgb
       + texture(uSrc, vUV + vec2(uTexel.x, -uTexel.y)).rgb + texture(uSrc, vUV + vec2(-uTexel.x, uTexel.y)).rgb;
    fragColor = vec4(s / 16.0, 1.0);
}
)GLSL";

// Temporal anti-aliasing: each frame is drawn with a sub-pixel shift; this
// pass blends it with the image of the frames before, found again where it
// was (from the depth and the previous camera). The old colour is kept
// within the range of the new pixel's neighbours, so that what moves (the
// grass, the animals) leaves no ghost.
const char* const kTaaSrc = R"GLSL(#version 330 core
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uCurrent;
uniform sampler2D uHistory;
uniform sampler2D uDepth;
uniform mat4 uReproject;     // this frame's clip space to the previous frame's (without the shifts)
uniform vec2 uTexel;
uniform float uHistoryOn;    // 0: start again (no history)

vec3 toYCoCg(vec3 c)
{
    return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)), dot(c, vec3(-0.25, 0.5, -0.25)));
}

vec3 fromYCoCg(vec3 c)
{
    return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

// The history, read with a sharp (Catmull-Rom) filter: following the
// camera does not blur it, frame after frame.
vec3 history(vec2 uv)
{
    vec2 size = 1.0 / uTexel;
    vec2 pos = uv * size;
    vec2 c = floor(pos - 0.5) + 0.5;
    vec2 f = pos - c;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 t0 = (c - 1.0) * uTexel;
    vec2 t3 = (c + 2.0) * uTexel;
    vec2 t12 = (c + w2 / w12) * uTexel;
    vec3 r = (texture(uHistory, vec2(t12.x, t0.y)).rgb * w12.x * w0.y
           + texture(uHistory, vec2(t0.x, t12.y)).rgb * w0.x * w12.y
           + texture(uHistory, t12).rgb * w12.x * w12.y
           + texture(uHistory, vec2(t3.x, t12.y)).rgb * w3.x * w12.y
           + texture(uHistory, vec2(t12.x, t3.y)).rgb * w12.x * w3.y);
    float w = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(r / w, vec3(0.0));
}

void main()
{
    vec3 cur = texture(uCurrent, vUV).rgb;
    // The neighbours (a cross): their range (box) and their spread, in
    // YCoCg; and the nearest depth around (the edges of things move with
    // the things).
    vec3 cY = toYCoCg(cur);
    vec3 m1 = cY, m2 = cY * cY;
    vec3 lo = cY, hi = cY;
    float depth = texture(uDepth, vUV).r;
    for (int k = 0; k < 4; ++k) {
        vec2 o = k == 0 ? vec2(1.0, 0.0) : k == 1 ? vec2(-1.0, 0.0) : k == 2 ? vec2(0.0, 1.0) : vec2(0.0, -1.0);
        vec2 uv = vUV + o * uTexel;
        vec3 s = toYCoCg(texture(uCurrent, uv).rgb);
        m1 += s;
        m2 += s * s;
        lo = min(lo, s);
        hi = max(hi, s);
        depth = min(depth, texture(uDepth, uv).r);
    }
    if (uHistoryOn < 0.5) {
        fragColor = vec4(cur, texture(uCurrent, vUV).a);
        return;
    }
    vec4 prev = uReproject * vec4(vUV * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec2 puv = prev.xy / prev.w * 0.5 + 0.5;
    if (puv.x < 0.0 || puv.y < 0.0 || puv.x > 1.0 || puv.y > 1.0) {
        fragColor = vec4(cur, texture(uCurrent, vUV).a);
        return;
    }
    // Still: read the old pixel itself (resampling it every frame, by a
    // rounding error, would blur it little by little).
    bool still = length((puv - vUV) / uTexel) < 0.02;
    vec3 mean = m1 / 5.0;
    vec3 sigma = sqrt(max(m2 / 5.0 - mean * mean, 0.0));
    vec3 bmin = max(lo, mean - 1.25 * sigma);
    vec3 bmax = min(hi, mean + 1.25 * sigma);
    vec3 h = toYCoCg(still ? texture(uHistory, vUV).rgb : history(puv));
    // Clip the old colour towards the centre of the box.
    vec3 centre = 0.5 * (bmax + bmin);
    vec3 ext = max(0.5 * (bmax - bmin), vec3(1e-4));
    vec3 v = h - centre;
    vec3 a = abs(v / ext);
    float ma = max(a.x, max(a.y, a.z));
    if (ma > 1.0) h = centre + v / ma;
    // More of the new frame when the image moves fast (less smearing), and
    // where the old colour had to be pulled back a lot.
    float motion = length((puv - vUV) / uTexel);
    float alpha = clamp(0.1 + motion * 0.015, 0.1, 0.35);
    // (weights by brightness: thin bright blades do not flicker)
    float wc = alpha / (1.0 + cY.x);
    float wh = (1.0 - alpha) / (1.0 + h.x);
    vec3 r = (cY * wc + h * wh) / (wc + wh);
    // The rain, the snow, the particles (marked in the alpha): this frame's,
    // not blended with the frames before (thin and quick, they would fade).
    float mark = texture(uCurrent, vUV).a;
    fragColor = vec4(mix(max(fromYCoCg(r), vec3(0.0)), cur, smoothstep(0.02, 0.2, mark)), mark);
}
)GLSL";

const char* const kCompositeSrc = R"GLSL(#version 330 core
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uScene;
uniform sampler2D uDepth;
uniform sampler2D uBloom;
uniform vec2 uTexel;
uniform float uBloomStrength;
uniform int uDof;
uniform float uFocus;      // distance in focus
uniform float uDofRange;   // the blur is full this far behind the focus
uniform float uDofSharp;   // sharp this far behind the focus (half as far in front)
uniform float uMaxBlur;    // pixels
uniform float uNear;
uniform float uFar;
uniform float uVignette;
uniform float uAO;          // ambient occlusion strength (0 off)
uniform float uProjScale;   // pixels per world unit at distance 1
uniform float uHeat;        // 0..1: heat haze over the ground
uniform float uTime;
uniform vec3 uGradeTint;    // colour mood of the season and the hour
uniform float uGradeSat;
uniform float uGradeContrast;
uniform vec3 uSunScreen;    // the sun on the screen (uv) and how visible (z)
uniform float uLensRain;    // 0..1: drops on the lens
uniform float uLensSnow;    // 0..1: flakes passing close
uniform float uSharpen;     // > 0: a light sharpening (after the temporal anti-aliasing)

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1.0, 0.0)), u.x), mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), u.x), u.y);
}

float linearDepth(vec2 uv)
{
    float z = texture(uDepth, uv).r * 2.0 - 1.0;
    return 2.0 * uNear * uFar / (uFar + uNear - z * (uFar - uNear));
}

float blurOf(float d)
{
    // Behind the focus: up to full blur; in front: a little less.
    float b = d - uFocus;
    b = b < 0.0 ? min(0.0, b + 0.5 * uDofSharp) * 1.6 : max(0.0, b - uDofSharp);
    return clamp(abs(b) / uDofRange, 0.0, 1.0) * uMaxBlur;
}

void main()
{
    vec2 suv = vUV;
    float dHere = linearDepth(vUV);
    // Heat haze: the air shimmers over the ground far away (hot afternoons).
    if (uHeat > 0.0) {
        float d = dHere;
        float w = smoothstep(10.0, 35.0, d) * (1.0 - smoothstep(120.0, 190.0, d)) * uHeat;
        vec2 n = vec2(noise(vUV * vec2(40.0, 90.0) + vec2(0.0, uTime * 3.0)), noise(vUV * vec2(55.0, 70.0) - vec2(uTime * 2.0, 0.0))) - 0.5;
        suv += n * w * 0.004;
    }
    vec3 col = texture(uScene, suv).rgb;
    if (uSharpen > 0.0) {
        // Gives back the crispness the blending of the frames takes away.
        vec3 nb = texture(uScene, suv + vec2(uTexel.x, 0.0)).rgb + texture(uScene, suv - vec2(uTexel.x, 0.0)).rgb
                + texture(uScene, suv + vec2(0.0, uTexel.y)).rgb + texture(uScene, suv - vec2(0.0, uTexel.y)).rgb;
        col = max(col + (col - nb * 0.25) * uSharpen, vec3(0.0));
    }
    // Ambient occlusion: darker in corners, at the foot of walls and trees,
    // under the snake (from the depth around each pixel).
    if (uAO > 0.0) {
        float d0 = dHere;
        if (d0 < uFar * 0.4) {
            float rPix = clamp(0.55 * uProjScale / d0, 2.0, 48.0);
            float occ = 0.0;
            float jitter = hash12(gl_FragCoord.xy) * 6.2831;
            for (int i = 0; i < 8; ++i) {
                float a = float(i) * 2.39996 + jitter;
                float r = rPix * sqrt((float(i) + 0.5) / 8.0);
                float ds = linearDepth(vUV + vec2(cos(a), sin(a)) * r * uTexel);
                // Only what is really close counts (a wall's foot, under the
                // snake): a tree far in front of the ground is no corner.
                float diff = d0 - ds;
                occ += smoothstep(0.03, 0.15, diff) * (1.0 - smoothstep(0.45, 0.9, diff));
            }
            // Far away the fog takes over.
            col *= 1.0 - uAO * occ / 8.0 * (1.0 - smoothstep(18.0, 40.0, d0));
        }
    }
    if (uDof != 0) {
        // The rain, the snow and the particles stay sharp (marked in the
        // alpha), and are not smeared over what is around them.
        float centre = blurOf(dHere) * (1.0 - smoothstep(0.02, 0.2, texture(uScene, vUV).a));
        vec3 sum = col;
        float total = 1.0;
        const int N = 32;
        for (int i = 1; i < N; ++i) {
            float r = sqrt(float(i) / float(N)) * uMaxBlur;
            // The radius only grows: past this pixel's own blur every
            // weight is zero, so the rest would add nothing.
            if (r - 1.0 >= centre) break;
            float a = float(i) * 2.39996;
            vec2 o = vec2(cos(a), sin(a)) * r;
            vec2 uv = vUV + o * uTexel;
            float sb = blurOf(linearDepth(uv));
            // A sample is used if both its blur and this pixel's blur reach
            // that far: sharp things are not smeared over a blurred
            // background, and stay sharp in front of it.
            vec4 sc = texture(uScene, uv + (suv - vUV));
            float w = smoothstep(r - 1.0, r + 0.5, min(sb, centre)) * (1.0 - smoothstep(0.02, 0.2, sc.a));
            sum += sc.rgb * w;
            total += w;
        }
        col = sum / total;
    }
    col += texture(uBloom, vUV).rgb * uBloomStrength;
    // Drops of rain on the lens: little lenses that come and go.
    if (uLensRain > 0.0) {
        vec2 g = vUV * vec2(9.0, 5.0);
        vec2 id = floor(g);
        float life = fract(uTime * 0.15 + hash12(id) * 7.0);
        vec2 c = vec2(hash12(id + 1.3), hash12(id + 2.7)) * 0.6 + 0.2;
        float r = 0.12 + 0.18 * hash12(id + 5.1);
        vec2 d = (fract(g) - c) / r;
        float inDrop = step(length(d), 1.0) * smoothstep(0.0, 0.1, life) * (1.0 - smoothstep(0.45, 0.6, life)) * step(0.55, hash12(id + 9.0));
        if (inDrop > 0.0) {
            // A drop flips and blurs what is behind it; no hard edge.
            vec3 seen = texture(uScene, vUV - d * r * vec2(1.0 / 9.0, 1.0 / 5.0) * 0.8).rgb;
            float soft = 1.0 - smoothstep(0.2, 1.0, length(d));
            col = mix(col, seen * 1.04 + 0.03, soft * inDrop * uLensRain * 0.7);
        }
    }
    // Snowflakes passing close to the camera: big and soft.
    if (uLensSnow > 0.0) {
        for (int i = 0; i < 7; ++i) {
            float h = hash12(vec2(float(i), 3.3));
            vec2 p = fract(vec2(h + uTime * (0.02 + 0.03 * h), hash12(vec2(float(i), 7.7)) - uTime * (0.06 + 0.05 * h)));
            float r = 0.02 + 0.03 * h;
            float flake = 1.0 - smoothstep(0.2 * r, r, length((vUV - p) * vec2(1.6, 1.0)));
            col += vec3(0.85, 0.88, 0.95) * flake * uLensSnow * 0.35;
        }
    }
    // A faint flare when the sun is in view.
    if (uSunScreen.z > 0.0 && texture(uDepth, uSunScreen.xy).r >= 0.9999) {
        vec2 axis = vec2(0.5) - uSunScreen.xy;
        col += vec3(1.0, 0.9, 0.7) * 0.25 * uSunScreen.z * exp(-length((vUV - uSunScreen.xy) * vec2(1.7, 1.0)) * 9.0);
        for (int k = 1; k <= 4; ++k) {
            vec2 gp = uSunScreen.xy + axis * (0.45 * float(k));
            float gs = 0.02 + 0.025 * float(k % 3);
            float ghost = 1.0 - smoothstep(gs * 0.6, gs, length((vUV - gp) * vec2(1.7, 1.0)));
            col += mix(vec3(0.6, 0.8, 1.0), vec3(1.0, 0.7, 0.5), float(k) / 4.0) * ghost * 0.05 * uSunScreen.z;
        }
    }
    // The colour mood: the season, the hour, the weather.
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    col = mix(vec3(lum), col, uGradeSat);
    col = (col - 0.5) * uGradeContrast + 0.5;
    col *= uGradeTint;
    vec2 q = vUV - 0.5;
    col *= 1.0 - uVignette * smoothstep(0.25, 0.85, dot(q, q) * 2.2);
    fragColor = vec4(col, 1.0);
}
)GLSL";

} // namespace

const char* kGrassVertex()
{
    if (g_grassVertex.empty())
        g_grassVertex = std::string("#version 330 core\n") + kCommon + kGrassVertexBody;
    return g_grassVertex.c_str();
}

const char* kGrassFragment()
{
    if (g_grassFragment.empty())
        g_grassFragment = std::string("#version 330 core\n") + kCommon + kLighting + kGrassFragmentBody;
    return g_grassFragment.c_str();
}

const char* const kPostVertex = kPostVertexSrc;
const char* const kDownsampleFragment = kDownsampleSrc;
const char* const kUpsampleFragment = kUpsampleSrc;
const char* const kCompositeFragment = kCompositeSrc;
const char* const kTaaFragment = kTaaSrc;

namespace {

std::string g_litFragment;
std::string g_skyFragment;
std::string g_cloudFragment;

} // namespace

const char* const kLitVertex = R"GLSL(#version 330 core
in vec3 aPosition;
in vec3 aNormal;
in vec2 aUV;
in vec3 aTangent;

uniform mat4 uModel;
uniform mat3 uNormalMat;
uniform mat4 uViewProj;
uniform vec3 uClipBox;   // x, y: board half size; z > 0: clip to the board
uniform vec4 uSway;      // trees: xy bend of the top (world), z leaf flutter, w tree height (0: none)
uniform float uTime;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
out vec3 vTangent;
out vec3 vLocalPos;
out vec4 vFogBank;   // fog banks in front of it, per vertex (for the small things)

vec3 sway(vec3 local, vec3 world)
{
    // The higher, the more it bends; the leaves flutter on their own.
    float k = clamp(local.z / uSway.w, 0.0, 1.0);
    k *= k;
    vec3 f = vec3(sin(uTime * 9.0 + dot(local, vec3(17.0, 11.0, 7.0))),
                  cos(uTime * 8.0 + dot(local, vec3(9.0, 13.0, 5.0))),
                  0.6 * sin(uTime * 11.0 + dot(local, vec3(5.0, 19.0, 3.0))));
    return world + vec3(uSway.xy * k, -0.2 * length(uSway.xy) * k) + f * uSway.z * k;
}

void main()
{
    vec4 wp = uModel * vec4(aPosition, 1.0);
    if (uSway.w > 0.0) wp.xyz = sway(aPosition, wp.xyz);
    vWorldPos = wp.xyz;
    vNormal = normalize(uNormalMat * aNormal);
    vTangent = normalize(mat3(uModel) * aTangent);
    vUV = aUV;
    vLocalPos = aPosition;
#ifdef FX_FOG
    vFogBank = fogBankAt(wp.xyz, 2);
#else
    vFogBank = vec4(0.0);
#endif
    gl_Position = uViewProj * wp;
    // With connected edges, the snake is drawn several times, shifted by
    // the board size, and clipped to the board.
    float on = uClipBox.z > 0.5 ? 1.0 : 0.0;
    float unclip = 1e5 * (1.0 - on);
    gl_ClipDistance[0] = uClipBox.x - wp.x + unclip;
    gl_ClipDistance[1] = uClipBox.x + wp.x + unclip;
    gl_ClipDistance[2] = uClipBox.y - wp.y + unclip;
    gl_ClipDistance[3] = uClipBox.y + wp.y + unclip;
}
)GLSL";

const char* kLitFragment()
{
    if (g_litFragment.empty())
        g_litFragment = std::string("#version 330 core\n") + kCommon + kLighting + kWaterFrost + kLitFragmentBody;
    return g_litFragment.c_str();
}

namespace {

std::string g_litVariants[4];
std::string g_grassVertexFog;

std::string fxDefines(int fx)
{
    std::string d;
    if (fx & kFxWater) d += "#define FX_WATER\n";
    if (fx & kFxFog) d += "#define FX_FOG\n#define FX_FOG_PIXEL\n";
    return d;
}

} // namespace

const char* kLitFragment(int fx)
{
    fx &= 3;
    if (fx == 0) return kLitFragment();
    std::string& s = g_litVariants[fx];
    if (s.empty()) s = std::string("#version 330 core\n") + fxDefines(fx) + kCommon + kLighting + kWaterFrost + kLitFragmentBody;
    return s.c_str();
}

const char* kLitVertexFx(int fx)
{
    if ((fx & kFxFog) == 0) return kLitVertex;
    static std::string src;
    if (src.empty()) {
        // The same program, with the fog banks (and what they need) in it.
        std::string body = kLitVertex;
        body = body.substr(body.find('\n') + 1);
        const std::string time = "uniform float uTime;\n";   // (kCommon has it)
        body.erase(body.find(time), time.size());
        src = std::string("#version 330 core\n#define FX_FOG\n") + kCommon + body;
    }
    return src.c_str();
}

const char* kGrassVertex(int fx)
{
    if ((fx & kFxFog) == 0) return kGrassVertex();
    if (g_grassVertexFog.empty())
        g_grassVertexFog = std::string("#version 330 core\n#define FX_FOG\n") + kCommon + kGrassVertexBody;
    return g_grassVertexFog.c_str();
}

const char* const kShadowVertex = R"GLSL(#version 330 core
in vec3 aPosition;
uniform mat4 uModel;
uniform mat4 uLightViewProj;
uniform vec3 uClipBox;
uniform vec4 uSway;
uniform float uTime;
void main()
{
    vec4 wp = uModel * vec4(aPosition, 1.0);
    if (uSway.w > 0.0) {
        float k = clamp(aPosition.z / uSway.w, 0.0, 1.0);
        k *= k;
        vec3 f = vec3(sin(uTime * 9.0 + dot(aPosition, vec3(17.0, 11.0, 7.0))),
                      cos(uTime * 8.0 + dot(aPosition, vec3(9.0, 13.0, 5.0))),
                      0.6 * sin(uTime * 11.0 + dot(aPosition, vec3(5.0, 19.0, 3.0))));
        wp.xyz += vec3(uSway.xy * k, -0.2 * length(uSway.xy) * k) + f * uSway.z * k;
    }
    gl_Position = uLightViewProj * wp;
    float unclip = uClipBox.z > 0.5 ? 0.0 : 1e5;
    gl_ClipDistance[0] = uClipBox.x - wp.x + unclip;
    gl_ClipDistance[1] = uClipBox.x + wp.x + unclip;
    gl_ClipDistance[2] = uClipBox.y - wp.y + unclip;
    gl_ClipDistance[3] = uClipBox.y + wp.y + unclip;
}
)GLSL";

const char* const kShadowFragment = R"GLSL(#version 330 core
void main() {}
)GLSL";

const char* const kSkyVertex = R"GLSL(#version 330 core
out vec2 vNdc;
void main()
{
    // Full screen triangle, no vertex buffer needed.
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;
    vNdc = p;
    gl_Position = vec4(p, 0.0, 1.0);
}
)GLSL";

// The low clouds of the view, at low resolution (see skyClouds).
const char* const kCloudFragmentBody = R"GLSL(
in vec2 vNdc;
out vec4 fragColor;
uniform mat4 uInvViewProj;
void main()
{
    vec4 p = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    fragColor = skyClouds(normalize(p.xyz / p.w - uCameraPos));
}
)GLSL";

const char* kCloudFragment()
{
    if (g_cloudFragment.empty())
        g_cloudFragment = std::string("#version 330 core\n") + kCommon + kCloudFragmentBody;
    return g_cloudFragment.c_str();
}

const char* kSkyFragment()
{
    if (g_skyFragment.empty())
        g_skyFragment = std::string("#version 330 core\n") + kCommon + kSkyFragmentBody;
    return g_skyFragment.c_str();
}

const char* const kOverlayVertex = R"GLSL(#version 330 core
in vec3 aPosition;
in vec2 aUV;
uniform mat4 uModel;
uniform mat4 uViewProj;
out vec2 vUV;
void main()
{
    vUV = aUV;
    gl_Position = uViewProj * uModel * vec4(aPosition, 1.0);
}
)GLSL";

const char* const kOverlayFragment = R"GLSL(#version 330 core
in vec2 vUV;
out vec4 fragColor;
uniform vec4 uColor;
uniform int uShape;   // 0: soft disc, 1: soft ring, 2: solid, 3: beam of light (fades along v),
                      // 4: a horseshoe print (the hoof pressed in, the shoe's rim deeper, open at the heel, -u)
void main()
{
    float d = length(vUV) * 2.0;   // 0 centre, 1 border
    float a = uShape == 0 ? 1.0 - smoothstep(0.3, 1.0, d)
            : uShape == 1 ? (1.0 - smoothstep(0.85, 1.0, d)) * smoothstep(0.55, 0.8, d)
            : uShape == 2 ? 1.0
            : uShape == 4 ? max(0.4 * (1.0 - smoothstep(0.5, 0.85, d)),
                                (1.0 - smoothstep(0.8, 1.0, d)) * smoothstep(0.45, 0.7, d) * smoothstep(-0.7, -0.3, vUV.x * 2.0))
                          : pow(1.0 - vUV.y, 1.4) * smoothstep(0.0, 0.1, vUV.y);
    fragColor = vec4(uColor.rgb * uColor.a * a, uColor.a * a);
}
)GLSL";

const char* const kParticleVertex = R"GLSL(#version 330 core
in vec3 aPosition;
in vec4 aColor;
in vec2 aUV;          // x: size in world units
uniform mat4 uViewProj;
uniform float uPointScale;
out vec4 vColor;
void main()
{
    gl_Position = uViewProj * vec4(aPosition, 1.0);
    gl_PointSize = max(1.0, aUV.x * uPointScale / gl_Position.w);
    vColor = aColor;
}
)GLSL";

const char* const kParticleFragment = R"GLSL(#version 330 core
in vec4 vColor;
out vec4 fragColor;
void main()
{
    float d = length(gl_PointCoord - 0.5) * 2.0;
    float a = 1.0 - smoothstep(0.2, 1.0, d);
    // Premultiplied: colour.a = 1 blends normally, colour.a = 0 adds light.
    fragColor = vec4(vColor.rgb * a, vColor.a * a);
}
)GLSL";

const char* const kPrecipFragment = R"GLSL(#version 330 core
in vec4 vColor;
out vec4 fragColor;
uniform int uPoints;   // 1: snowflakes (soft discs), 0: rain streaks (lines)
void main()
{
    float a = 1.0;
    if (uPoints != 0) a = 1.0 - smoothstep(0.3, 1.0, length(gl_PointCoord - 0.5) * 2.0);
    // Alpha 0: adds light (lightning), otherwise blends.
    vec3 rgb = vColor.a > 0.0 ? vColor.rgb * vColor.a : vColor.rgb;
    fragColor = vec4(rgb * a, vColor.a * a);
}
)GLSL";

const char* const kHudVertex = R"GLSL(#version 330 core
in vec3 aPosition;    // pixels, origin at the top left
in vec4 aColor;
uniform vec2 uScreen;
out vec4 vColor;
void main()
{
    vColor = aColor;
    gl_Position = vec4(aPosition.x / uScreen.x * 2.0 - 1.0, 1.0 - aPosition.y / uScreen.y * 2.0, 0.0, 1.0);
}
)GLSL";

const char* const kHudFragment = R"GLSL(#version 330 core
in vec4 vColor;
out vec4 fragColor;
void main()
{
    fragColor = vColor;
}
)GLSL";

const char* const kWaterFxVertex = R"GLSL(#version 330 core
in vec3 aPosition;
in vec4 aColor;
in vec2 aUV;
uniform mat4 uViewProj;
uniform float uPointScale;
out vec4 vColor;
out vec2 vUV;
void main()
{
    gl_Position = uViewProj * vec4(aPosition, 1.0);
    // (capped: a pellet passing just in front of the lens is not a ball filling the view)
    gl_PointSize = clamp(aUV.x * uPointScale / gl_Position.w, 1.5, 14.0);
    vColor = aColor;
    vUV = aUV;
}
)GLSL";

const char* const kWaterFxFragment = R"GLSL(#version 330 core
in vec4 vColor;
in vec2 vUV;
out vec4 fragColor;
uniform float uTime;
uniform int uMode;   // 0: falling water (u across, v down in world units), 1: foam (u, v in -1..1),
                     // 2: hail pellets (points), 3: streaks of falling hail (lines)

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float noise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1.0, 0.0)), u.x), mix(hash12(i + vec2(0.0, 1.0)), hash12(i + vec2(1.0, 1.0)), u.x), u.y);
}

void main()
{
    if (uMode == 0) {
        // Streaks running down, a wavering edge.
        float u = vUV.x;
        float v = vUV.y;
        float wob = 0.22 * (noise(vec2(v * 3.0 - uTime * 5.0, 1.7)) - 0.5);
        float edge = 1.0 - smoothstep(0.5, 1.0, abs(u + wob));
        float s1 = noise(vec2(u * 4.0 + 3.0, v * 1.3 - uTime * 7.5));
        float s2 = noise(vec2(u * 10.0, v * 3.8 - uTime * 12.0));
        float streak = s1 * 0.6 + s2 * 0.4;
        float a = vColor.a * edge * (0.22 + 0.78 * smoothstep(0.3, 0.75, streak));
        vec3 c = vColor.rgb * (0.7 + 0.6 * streak);
        fragColor = vec4(c * a, a);
    } else if (uMode == 2) {
        // A small ball of ice: crisp, lit from above.
        vec2 q = gl_PointCoord - 0.5;
        float d = length(q) * 2.0;
        float a = 1.0 - smoothstep(0.7, 1.0, d);
        float shade = 0.82 + 0.3 * clamp(0.6 - q.y * 1.6 - q.x * 0.6, 0.0, 1.0);
        fragColor = vec4(vColor.rgb * shade * a, vColor.a * a);
    } else if (uMode == 3) {
        fragColor = vColor;
    } else {
        // Churning white foam, bubbling.
        float r = length(vUV);
        float churn = noise(vUV * 4.0 + vec2(uTime * 1.6, -uTime * 1.1)) * 0.6 + noise(vUV * 10.0 - uTime * 2.5) * 0.4;
        float a = (1.0 - smoothstep(0.3, 1.0, r + 0.4 * (churn - 0.5))) * (0.4 + 0.6 * smoothstep(0.3, 0.7, churn)) * vColor.a;
        fragColor = vec4(vColor.rgb * a, a * 0.9);
    }
}
)GLSL";

} // namespace render::shaders
