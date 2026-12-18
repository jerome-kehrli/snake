// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "audio/audio.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <mutex>
#include <random>
#include <vector>

#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#include "miniaudio.h"

namespace audio {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 2.0f * kPi;

// --- tiny synthesizer ---------------------------------------------------------

struct Synth
{
    float rate = 48000.0f;
    std::mt19937 rng{ 2010u };

    float noise() { return std::uniform_real_distribution<float>(-1.0f, 1.0f)(rng); }
    size_t samples(float seconds) const { return static_cast<size_t>(seconds * rate); }

    // Adds `src` into `dst` at time `at` (seconds).
    void mix(std::vector<float>& dst, const std::vector<float>& src, float at, float gain = 1.0f) const
    {
        const size_t start = samples(at);
        if (dst.size() < start + src.size()) dst.resize(start + src.size(), 0.0f);
        for (size_t i = 0; i < src.size(); ++i) dst[start + i] += src[i] * gain;
    }

    // A sine sweep from f0 to f1 with an attack / exponential decay envelope.
    std::vector<float> tone(float seconds, float f0, float f1, float attack, float decay, float vibrato = 0.0f)
    {
        std::vector<float> out(samples(seconds));
        float phase = 0.0f;
        for (size_t i = 0; i < out.size(); ++i) {
            const float t = static_cast<float>(i) / rate;
            const float u = t / seconds;
            float f = f0 * std::pow(f1 / f0, u);
            if (vibrato > 0.0f) f *= 1.0f + 0.06f * std::sin(kTwoPi * vibrato * t);
            phase += kTwoPi * f / rate;
            const float env = std::min(1.0f, t / std::max(attack, 1e-4f)) * std::exp(-t / decay);
            out[i] = std::sin(phase) * env;
        }
        return out;
    }

    // A bell: a few inharmonic partials.
    std::vector<float> bell(float f, float seconds)
    {
        std::vector<float> out(samples(seconds));
        const float partials[3] = { 1.0f, 2.76f, 5.40f };
        const float amps[3] = { 1.0f, 0.4f, 0.18f };
        for (size_t i = 0; i < out.size(); ++i) {
            const float t = static_cast<float>(i) / rate;
            float v = 0.0f;
            for (int k = 0; k < 3; ++k)
                v += amps[k] * std::sin(kTwoPi * f * partials[k] * t) * std::exp(-t * (3.0f + 4.0f * static_cast<float>(k)));
            out[i] = v * std::min(1.0f, t / 0.003f) * 0.6f;
        }
        return out;
    }

    // Filtered noise: low-pass at `lo`... high-pass at `hi`, with an envelope.
    std::vector<float> noiseBurst(float seconds, float lowCut, float highCut, float attack, float decay)
    {
        std::vector<float> out(samples(seconds));
        const float aLow = 1.0f - std::exp(-kTwoPi * highCut / rate);
        const float aHigh = 1.0f - std::exp(-kTwoPi * lowCut / rate);
        float lp = 0.0f;
        float hp = 0.0f;
        for (size_t i = 0; i < out.size(); ++i) {
            const float t = static_cast<float>(i) / rate;
            lp += aLow * (noise() - lp);
            hp += aHigh * (lp - hp);
            const float env = std::min(1.0f, t / std::max(attack, 1e-4f)) * std::exp(-t / decay);
            out[i] = (lp - hp) * env * 2.0f;
        }
        return out;
    }

    void normalize(std::vector<float>& v, float peak) const
    {
        float m = 1e-6f;
        for (float x : v) m = std::max(m, std::fabs(x));
        for (float& x : v) x *= peak / m;
    }
};

std::vector<float> crunch(Synth& s)
{
    std::vector<float> out;
    s.mix(out, s.noiseBurst(0.07f, 900.0f, 6000.0f, 0.002f, 0.018f), 0.0f, 1.0f);
    s.mix(out, s.tone(0.07f, 190.0f, 90.0f, 0.002f, 0.025f), 0.0f, 0.6f);
    s.mix(out, s.noiseBurst(0.07f, 700.0f, 5000.0f, 0.002f, 0.015f), 0.065f, 0.75f);
    s.mix(out, s.noiseBurst(0.06f, 800.0f, 5500.0f, 0.002f, 0.012f), 0.12f, 0.45f);
    // Gulp.
    s.mix(out, s.tone(0.16f, 420.0f, 150.0f, 0.01f, 0.06f), 0.16f, 0.35f);
    s.normalize(out, 0.8f);
    return out;
}

std::vector<float> squeak(Synth& s, float pitch)
{
    std::vector<float> out = s.tone(0.12f, 2300.0f * pitch, 3100.0f * pitch, 0.008f, 0.05f, 28.0f);
    s.mix(out, s.tone(0.10f, 3000.0f * pitch, 2100.0f * pitch, 0.008f, 0.04f, 30.0f), 0.09f, 0.8f);
    return out;
}

std::vector<float> birdCall(Synth& s);

std::vector<std::vector<float>> synthesize(float rate)
{
    Synth s;
    s.rate = rate;
    std::vector<std::vector<float>> sounds(static_cast<size_t>(Sound::Count));
    auto at = [&](Sound k) -> std::vector<float>& { return sounds[static_cast<size_t>(k)]; };

    at(Sound::Eat) = crunch(s);

    {   // Golden apple: crunch and a bright arpeggio.
        std::vector<float> v = crunch(s);
        const float notes[4] = { 1046.5f, 1318.5f, 1568.0f, 2093.0f };
        for (int i = 0; i < 4; ++i) s.mix(v, s.bell(notes[i], 0.9f), 0.05f + 0.07f * static_cast<float>(i), 0.55f);
        s.normalize(v, 0.85f);
        at(Sound::Golden) = std::move(v);
    }
    {
        std::vector<float> v = squeak(s, 1.0f);
        s.mix(v, crunch(s), 0.12f, 0.9f);
        s.normalize(v, 0.8f);
        at(Sound::MouseCaught) = std::move(v);
    }
    {
        std::vector<float> v = squeak(s, 1.1f);
        s.mix(v, squeak(s, 1.25f), 0.22f, 0.8f);
        s.normalize(v, 0.45f);
        at(Sound::MouseAppears) = std::move(v);
    }
    {   // Sparkle: a few high pings.
        std::vector<float> v;
        const float pings[5] = { 2637.0f, 3136.0f, 3951.0f, 3520.0f, 4186.0f };
        for (int i = 0; i < 5; ++i) s.mix(v, s.bell(pings[i], 0.5f), 0.06f * static_cast<float>(i), 0.5f);
        s.normalize(v, 0.4f);
        at(Sound::BonusAppears) = std::move(v);
    }
    {
        std::vector<float> v = s.noiseBurst(0.5f, 300.0f, 2500.0f, 0.02f, 0.12f);
        s.mix(v, s.tone(0.3f, 700.0f, 260.0f, 0.01f, 0.1f), 0.0f, 0.4f);
        s.normalize(v, 0.4f);
        at(Sound::BonusGone) = std::move(v);
    }
    {   // Death: a long hiss with a tremolo, and a thud.
        std::vector<float> hiss = s.noiseBurst(1.3f, 2500.0f, 9000.0f, 0.04f, 0.45f);
        for (size_t i = 0; i < hiss.size(); ++i) {
            const float t = static_cast<float>(i) / rate;
            hiss[i] *= 0.75f + 0.25f * std::sin(kTwoPi * 11.0f * t);
        }
        std::vector<float> v;
        s.mix(v, s.tone(0.45f, 95.0f, 45.0f, 0.003f, 0.14f), 0.0f, 1.0f);
        s.mix(v, s.noiseBurst(0.15f, 80.0f, 800.0f, 0.002f, 0.04f), 0.0f, 0.6f);
        s.mix(v, hiss, 0.05f, 0.7f);
        s.normalize(v, 0.85f);
        at(Sound::Death) = std::move(v);
    }
    {
        std::vector<float> v;
        const float notes[4] = { 784.0f, 1046.5f, 1318.5f, 1568.0f };
        for (int i = 0; i < 4; ++i) {
            const float len = i == 3 ? 0.6f : 0.14f;
            std::vector<float> n = s.tone(len, notes[i], notes[i], 0.005f, i == 3 ? 0.25f : 0.08f);
            std::vector<float> h = s.tone(len, notes[i] * 2.0f, notes[i] * 2.0f, 0.005f, 0.06f);
            s.mix(v, n, 0.11f * static_cast<float>(i), 0.6f);
            s.mix(v, h, 0.11f * static_cast<float>(i), 0.15f);
        }
        s.normalize(v, 0.6f);
        at(Sound::NewBest) = std::move(v);
    }
    {
        std::vector<float> v;
        const float notes[8] = { 523.3f, 659.3f, 784.0f, 1046.5f, 784.0f, 1046.5f, 1318.5f, 2093.0f };
        for (int i = 0; i < 8; ++i) s.mix(v, s.bell(notes[i], 1.2f), 0.12f * static_cast<float>(i), 0.5f);
        s.normalize(v, 0.7f);
        at(Sound::Win) = std::move(v);
    }
    {   // Shed: the rustle of dry skin.
        std::vector<float> v = s.noiseBurst(0.9f, 2000.0f, 8000.0f, 0.05f, 0.3f);
        for (size_t i = 0; i < v.size(); ++i)
            if (s.noise() > 0.97f) v[i] *= 4.0f;   // crackles
        s.normalize(v, 0.35f);
        at(Sound::Shed) = std::move(v);
    }
    {
        std::vector<float> v = s.tone(0.05f, 1400.0f, 1300.0f, 0.002f, 0.015f);
        s.normalize(v, 0.25f);
        at(Sound::MenuMove) = std::move(v);
    }
    {   // Thunder: a sharp crack, then a rumble rolling in several peals.
        // Most of its body sits between 100 and 600 Hz, so that it is heard
        // on laptop speakers too, with a deep layer below for headphones.
        std::vector<float> v;
        s.mix(v, s.noiseBurst(0.35f, 400.0f, 6000.0f, 0.002f, 0.05f), 0.0f, 0.55f);
        std::vector<float> rumble(s.samples(5.0f));
        const float aHi = 1.0f - std::exp(-kTwoPi * 520.0f / rate);   // top of the body
        const float aLo = 1.0f - std::exp(-kTwoPi * 110.0f / rate);   // its bottom
        const float aDeep = 1.0f - std::exp(-kTwoPi * 70.0f / rate);  // the deep layer
        float h1 = 0.0f, h2 = 0.0f, l1 = 0.0f, l2 = 0.0f, d1 = 0.0f, d2 = 0.0f;
        // Peals: a few rolls at random moments, each swelling and dying away.
        float pealAt[5], pealLen[5], pealGain[5];
        for (int k = 0; k < 5; ++k) {
            pealAt[k] = k == 0 ? 0.0f : 0.25f + 0.9f * static_cast<float>(k) * (0.75f + 0.25f * s.noise());
            pealLen[k] = 0.5f + 0.35f * (s.noise() * 0.5f + 0.5f);
            pealGain[k] = k == 0 ? 1.0f : 0.85f * std::pow(0.72f, static_cast<float>(k)) * (0.8f + 0.2f * s.noise());
        }
        float flutter = 1.0f, flutterTarget = 1.0f;
        for (size_t i = 0; i < rumble.size(); ++i) {
            const float t = static_cast<float>(i) / rate;
            const float n = s.noise();
            h1 += aHi * (n - h1);
            h2 += aHi * (h1 - h2);
            l1 += aLo * (h2 - l1);
            l2 += aLo * (l1 - l2);
            d1 += aDeep * (n - d1);
            d2 += aDeep * (d1 - d2);
            const float body = h2 - l2;   // band: about 110 to 520 Hz
            float env = 0.0f;
            for (int k = 0; k < 5; ++k) {
                const float u = t - pealAt[k];
                if (u < 0.0f) continue;
                env += pealGain[k] * std::min(1.0f, u / 0.08f) * std::exp(-u / pealLen[k]);
            }
            if (i % static_cast<size_t>(rate * 0.07f) == 0) flutterTarget = 0.55f + 0.45f * (s.noise() * 0.5f + 0.5f);
            flutter += (flutterTarget - flutter) * 0.002f;
            rumble[i] = (body * 3.2f + d2 * 1.6f) * env * flutter;
        }
        s.normalize(rumble, 1.0f);
        s.mix(v, rumble, 0.03f, 1.0f);
        s.normalize(v, 0.95f);
        at(Sound::Thunder) = std::move(v);
    }
    at(Sound::Chirp) = birdCall(s);
    {   // Hawk: a long descending scream, with a rasp.
        std::vector<float> v = s.tone(1.1f, 3000.0f, 1700.0f, 0.05f, 0.45f, 9.0f);
        std::vector<float> rasp = s.noiseBurst(1.1f, 1500.0f, 5000.0f, 0.05f, 0.4f);
        s.mix(v, rasp, 0.0f, 0.25f);
        s.normalize(v, 0.5f);
        at(Sound::HawkCry) = std::move(v);
    }
    {   // Frog: "rib-bit", two rough low pulses.
        std::vector<float> v;
        for (int k = 0; k < 2; ++k) {
            std::vector<float> p(s.samples(0.13f));
            for (size_t i = 0; i < p.size(); ++i) {
                const float t = static_cast<float>(i) / rate;
                const float f = (k == 0 ? 260.0f : 300.0f) * (1.0f - 0.2f * t / 0.13f);
                const float pulse = 0.5f + 0.5f * std::sin(kTwoPi * 45.0f * t);
                const float env = std::min(1.0f, t / 0.01f) * std::exp(-t / 0.06f);
                p[i] = (std::sin(kTwoPi * f * t) + 0.5f * std::sin(kTwoPi * f * 2.0f * t)) * pulse * env;
            }
            s.mix(v, p, 0.16f * static_cast<float>(k), 1.0f);
        }
        s.normalize(v, 0.6f);
        at(Sound::Croak) = std::move(v);
    }
    {   // Bear: a low, rough growl.
        std::vector<float> v(s.samples(1.3f));
        float rough = 0.0f, phase = 0.0f;
        const float a = 1.0f - std::exp(-kTwoPi * 35.0f / rate);
        for (size_t i = 0; i < v.size(); ++i) {
            const float t = static_cast<float>(i) / rate;
            rough += a * (s.noise() - rough);
            const float f = 88.0f + 14.0f * std::sin(kTwoPi * 1.1f * t) + 25.0f * rough;
            phase += kTwoPi * f / rate;
            const float env = std::min(1.0f, t / 0.18f) * std::exp(-std::max(0.0f, t - 0.35f) / 0.35f);
            v[i] = (std::sin(phase) + 0.6f * std::sin(2.0f * phase) + 0.35f * std::sin(3.0f * phase))
                 * (0.55f + 0.45f * std::fabs(rough) * 4.0f) * env;
        }
        s.mix(v, s.noiseBurst(1.1f, 120.0f, 700.0f, 0.15f, 0.4f), 0.0f, 0.5f);
        s.normalize(v, 0.75f);
        at(Sound::Growl) = std::move(v);
    }
    {   // Deer: two short hoarse barks.
        std::vector<float> v;
        for (int k = 0; k < 2; ++k) {
            const float t0 = 0.32f * static_cast<float>(k);
            s.mix(v, s.tone(0.28f, 640.0f, 380.0f, 0.01f, 0.09f, 6.0f), t0, 0.8f);
            s.mix(v, s.noiseBurst(0.25f, 500.0f, 2600.0f, 0.005f, 0.07f), t0, 0.6f);
        }
        s.normalize(v, 0.55f);
        at(Sound::DeerCall) = std::move(v);
    }
    {   // Rabbit: thumps of a hind foot.
        std::vector<float> v;
        for (int k = 0; k < 2; ++k) {
            s.mix(v, s.tone(0.16f, 75.0f, 45.0f, 0.002f, 0.04f), 0.13f * static_cast<float>(k), 1.0f);
            s.mix(v, s.noiseBurst(0.06f, 60.0f, 500.0f, 0.001f, 0.015f), 0.13f * static_cast<float>(k), 0.5f);
        }
        s.normalize(v, 0.6f);
        at(Sound::Thump) = std::move(v);
    }
    {   // Ladder: a dry wooden creak (the wood sticks and slips).
        std::vector<float> v(s.samples(0.35f));
        float phase = 0.0f;
        for (size_t i = 0; i < v.size(); ++i) {
            const float t = static_cast<float>(i) / rate;
            phase += kTwoPi * (520.0f - 60.0f * t / 0.35f) / rate;
            const float stick = std::pow(0.5f + 0.5f * std::sin(kTwoPi * (38.0f + 6.0f * s.noise()) * t), 6.0f);
            const float env = std::min(1.0f, t / 0.03f) * std::exp(-t / 0.15f);
            v[i] = (std::sin(phase) + 0.5f * std::sin(2.7f * phase)) * stick * env + 0.08f * s.noise() * env;
        }
        s.normalize(v, 0.35f);
        at(Sound::Creak) = std::move(v);
    }
    {   // Grapnel: iron on stone, a bright clink and a smaller bounce.
        std::vector<float> v = s.bell(2350.0f, 0.35f);
        s.mix(v, s.bell(3120.0f, 0.2f), 0.0f, 0.5f);
        s.mix(v, s.noiseBurst(0.03f, 1500.0f, 9000.0f, 0.0005f, 0.008f), 0.0f, 0.6f);
        s.mix(v, s.bell(2400.0f, 0.15f), 0.09f, 0.35f);
        s.normalize(v, 0.3f);
        at(Sound::Clink) = std::move(v);
    }
    {   // Earth crumbling: many tiny falls of soil, and a soft rumble.
        std::vector<float> v;
        for (int k = 0; k < 40; ++k) {
            const float t = 0.7f * std::pow(static_cast<float>(k) / 40.0f, 1.4f) + 0.02f * (s.noise() * 0.5f + 0.5f);
            s.mix(v, s.noiseBurst(0.03f, 300.0f, 2200.0f, 0.001f, 0.006f), t, 0.3f + 0.4f * (s.noise() * 0.5f + 0.5f));
        }
        s.mix(v, s.noiseBurst(0.6f, 40.0f, 300.0f, 0.05f, 0.2f), 0.0f, 0.5f);
        s.normalize(v, 0.4f);
        at(Sound::Burrow) = std::move(v);
    }
    {   // Eagle: three deep beats of large wings.
        std::vector<float> v;
        for (int k = 0; k < 3; ++k) s.mix(v, s.noiseBurst(0.3f, 150.0f, 1200.0f, 0.06f, 0.09f), 0.28f * static_cast<float>(k), 1.0f);
        s.normalize(v, 0.45f);
        at(Sound::WingFlap) = std::move(v);
    }
    {   // Splash: a burst of water, and a few drops.
        std::vector<float> v = s.noiseBurst(0.4f, 500.0f, 6500.0f, 0.003f, 0.1f);
        for (int k = 0; k < 5; ++k)
            s.mix(v, s.tone(0.05f, 1500.0f + 300.0f * static_cast<float>(k), 2400.0f + 200.0f * static_cast<float>(k), 0.002f, 0.015f),
                  0.06f + 0.05f * static_cast<float>(k), 0.25f);
        s.normalize(v, 0.5f);
        at(Sound::Splash) = std::move(v);
    }
    {   // Crow: two harsh "caws".
        std::vector<float> v;
        for (int k = 0; k < 2; ++k) {
            std::vector<float> c(s.samples(0.3f));
            float phase = 0.0f;
            for (size_t i = 0; i < c.size(); ++i) {
                const float t = static_cast<float>(i) / rate;
                phase += kTwoPi * (520.0f - 180.0f * t / 0.3f) / rate;
                const float env = std::min(1.0f, t / 0.02f) * std::exp(-t / 0.12f);
                const float rasp = 0.6f + 0.4f * std::sin(kTwoPi * 70.0f * t);
                c[i] = (std::sin(phase) + 0.7f * std::sin(2.0f * phase) + 0.5f * std::sin(3.0f * phase)) * rasp * env
                     + 0.25f * s.noise() * env;
            }
            s.mix(v, c, 0.36f * static_cast<float>(k), 1.0f);
        }
        s.normalize(v, 0.5f);
        at(Sound::Caw) = std::move(v);
    }
    {   // Fox: a short high yip, twice.
        std::vector<float> v;
        for (int k = 0; k < 2; ++k) s.mix(v, s.tone(0.18f, 900.0f, 1500.0f, 0.01f, 0.06f, 12.0f), 0.22f * static_cast<float>(k), 1.0f);
        s.normalize(v, 0.45f);
        at(Sound::Yip) = std::move(v);
    }
    {   // Ice: a long scrape.
        std::vector<float> v = s.noiseBurst(0.8f, 1800.0f, 7000.0f, 0.04f, 0.35f);
        s.mix(v, s.tone(0.8f, 1900.0f, 1600.0f, 0.04f, 0.3f), 0.0f, 0.15f);
        s.normalize(v, 0.35f);
        at(Sound::Slide) = std::move(v);
    }
    {   // The snake hisses.
        std::vector<float> v = s.noiseBurst(0.9f, 3000.0f, 9500.0f, 0.06f, 0.35f);
        for (size_t i = 0; i < v.size(); ++i) v[i] *= 0.8f + 0.2f * std::sin(kTwoPi * 7.0f * static_cast<float>(i) / rate);
        s.normalize(v, 0.45f);
        at(Sound::Hiss) = std::move(v);
    }
    {
        std::vector<float> v = s.tone(0.07f, 880.0f, 880.0f, 0.003f, 0.03f);
        s.mix(v, s.tone(0.12f, 1318.5f, 1318.5f, 0.003f, 0.05f), 0.06f, 1.0f);
        s.normalize(v, 0.3f);
        at(Sound::MenuSelect) = std::move(v);
    }
    {   // An owl: "hoo ... hoo-hoo", soft and low, with a breath in it.
        std::vector<float> v;
        const float starts[3] = { 0.0f, 0.75f, 1.05f };
        const float lens[3] = { 0.55f, 0.25f, 0.45f };
        for (int k = 0; k < 3; ++k) {
            s.mix(v, s.tone(lens[k], 410.0f, 375.0f, 0.06f, lens[k] * 0.45f, 0.004f), starts[k], 1.0f);
            s.mix(v, s.noiseBurst(lens[k], 250.0f, 900.0f, 0.06f, lens[k] * 0.4f), starts[k], 0.12f);
        }
        s.normalize(v, 0.4f);
        at(Sound::Hoot) = std::move(v);
    }
    {   // Frogs on a rainy night: a few voices, each puffing its throat in a
        // run of rough pulsed croaks ("krek-krek-krek"), overlapping; a
        // tree frog trills high above them.
        std::vector<float> v;
        const float bases[4] = { 190.0f, 245.0f, 310.0f, 150.0f };
        const float rates[4] = { 38.0f, 52.0f, 44.0f, 30.0f };
        for (int voice = 0; voice < 4; ++voice) {
            float when = 0.05f + 0.21f * static_cast<float>(voice) + 0.05f * (s.noise() * 0.5f + 0.5f);
            const int croaks = 4 + static_cast<int>(s.rng() % 3u);
            for (int k = 0; k < croaks && when < 2.3f; ++k) {
                const float len = 0.14f + 0.08f * (s.noise() * 0.5f + 0.5f);
                const float f0 = bases[voice] * (1.0f + 0.04f * s.noise());
                std::vector<float> p(s.samples(len));
                for (size_t i = 0; i < p.size(); ++i) {
                    const float t = static_cast<float>(i) / rate;
                    const float f = f0 * (1.0f + 0.12f * t / len);   // the throat swells: the pitch rises a little
                    const float pulse = std::pow(0.5f + 0.5f * std::sin(kTwoPi * rates[voice] * t), 3.0f);
                    const float env = std::min(1.0f, t / 0.012f) * std::exp(-t / (len * 0.45f));
                    p[i] = (std::sin(kTwoPi * f * t) + 0.6f * std::sin(kTwoPi * 2.0f * f * t) + 0.3f * std::sin(kTwoPi * 3.0f * f * t))
                         * pulse * env;
                }
                s.mix(v, p, when, voice == 3 ? 0.7f : 1.0f);
                when += len + 0.08f + 0.18f * (s.noise() * 0.5f + 0.5f);
            }
        }
        for (int k = 0; k < 3; ++k) {
            std::vector<float> tr(s.samples(0.35f));
            for (size_t i = 0; i < tr.size(); ++i) {
                const float t = static_cast<float>(i) / rate;
                const float trill = 0.5f + 0.5f * std::sin(kTwoPi * 24.0f * t);
                const float env = std::min(1.0f, t / 0.03f) * std::exp(-t / 0.12f);
                tr[i] = std::sin(kTwoPi * 1650.0f * t) * trill * env;
            }
            s.mix(v, tr, 0.4f + 0.7f * static_cast<float>(k), 0.18f);
        }
        // Fade out (no click).
        for (size_t i = 0; i < v.size(); ++i) {
            const float t = static_cast<float>(v.size() - i) / rate;
            v[i] *= std::min(1.0f, t / 0.15f);
        }
        s.normalize(v, 0.55f);
        at(Sound::FrogChorus) = std::move(v);
    }
    {   // Geese, far up: nasal "honks" of a few birds, answering each other.
        std::vector<float> v;
        const float pitches[3] = { 330.0f, 410.0f, 370.0f };
        float when = 0.0f;
        for (int k = 0; k < 7; ++k) {
            const float f0 = pitches[k % 3] * (1.0f + 0.03f * s.noise());
            const float len = 0.16f + 0.05f * (s.noise() * 0.5f + 0.5f);
            std::vector<float> h(s.samples(len));
            float phase = 0.0f;
            for (size_t i = 0; i < h.size(); ++i) {
                const float t = static_cast<float>(i) / rate;
                const float u = t / len;
                const float f = f0 * (1.0f + 0.18f * std::sin(kPi * u));   // up and down: "ha-onk"
                phase += kTwoPi * f / rate;
                const float env = std::min(1.0f, t / 0.015f) * std::exp(-t / (len * 0.6f));
                float x = 0.0f;
                for (int n = 1; n <= 6; ++n) x += std::sin(static_cast<float>(n) * phase) / static_cast<float>(n) * (n == 3 ? 1.6f : 1.0f);
                h[i] = x * env;
            }
            s.mix(v, h, when, 0.7f + 0.3f * (s.noise() * 0.5f + 0.5f));
            when += 0.22f + 0.2f * (s.noise() * 0.5f + 0.5f);
        }
        // Far away: the high partials are softened.
        float lp = 0.0f;
        const float a = 1.0f - std::exp(-kTwoPi * 1800.0f / rate);
        for (float& x : v) {
            lp += a * (x - lp);
            x = lp;
        }
        for (size_t i = 0; i < v.size(); ++i) v[i] *= std::min(1.0f, static_cast<float>(v.size() - i) / rate / 0.08f);
        s.normalize(v, 0.4f);
        at(Sound::Honk) = std::move(v);
    }
    {   // Hail: pellets ticking and clacking everywhere, a dull drumming under it.
        const float len = 2.0f;
        std::vector<float> v = s.noiseBurst(len, 60.0f, 420.0f, 0.15f, 30.0f);
        for (float& x : v) x *= 0.35f;
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        for (int k = 0; k < 260; ++k) {
            const float at = u(s.rng) * (len - 0.03f);
            const float loud = 0.25f + 0.75f * u(s.rng) * u(s.rng);
            // A hard tick (on stone), or a softer thud (on grass).
            if (u(s.rng) < 0.6f) {
                s.mix(v, s.noiseBurst(0.02f, 2500.0f, 9000.0f, 0.0005f, 0.004f), at, loud);
                const float f = 1800.0f + 2600.0f * u(s.rng);
                s.mix(v, s.tone(0.02f, f, f * 0.9f, 0.0005f, 0.004f), at, 0.35f * loud);
            } else {
                s.mix(v, s.noiseBurst(0.04f, 300.0f, 2500.0f, 0.001f, 0.010f), at, 0.7f * loud);
            }
        }
        v.resize(s.samples(len));
        // Soft ends: the copies overlap without a click.
        const size_t fade = s.samples(0.25f);
        for (size_t i = 0; i < fade && i < v.size(); ++i) {
            const float g = static_cast<float>(i) / static_cast<float>(fade);
            v[i] *= g;
            v[v.size() - 1 - i] *= g;
        }
        s.normalize(v, 0.5f);
        at(Sound::Hail) = std::move(v);
    }
    // The farm animals: a voiced sound whose pitch follows `pitch` (0..1 of
    // the length), its harmonics shaped by two formants (the mouth), with
    // a little breath in it; soft at both ends.
    auto voice = [&](float len, const std::function<float(float)>& pitch, float f1, float f2, float breath, float attack,
                     float release) {
        std::vector<float> v(s.samples(len));
        float phase = 0.0f, lp = 0.0f;
        for (size_t i = 0; i < v.size(); ++i) {
            const float t = static_cast<float>(i) / rate;
            const float u = t / len;
            const float f0 = pitch(u);
            phase += kTwoPi * f0 / rate;
            if (phase > kTwoPi * 64.0f) phase -= kTwoPi * 64.0f;
            float x = 0.0f;
            for (int n = 1; n <= 24; ++n) {
                const float f = f0 * static_cast<float>(n);
                if (f > 7000.0f) break;
                const float a = std::exp(-std::pow((f - f1) / (0.6f * f1), 2.0f)) + 0.6f * std::exp(-std::pow((f - f2) / (0.35f * f2), 2.0f));
                x += a * std::sin(static_cast<float>(n) * phase) / std::sqrt(static_cast<float>(n));
            }
            lp += 0.2f * (s.noise() - lp);
            x += breath * lp;
            const float env = std::min(1.0f, t / attack) * std::min(1.0f, (len - t) / release);
            v[i] = x * env * env;
        }
        return v;
    };
    {   // A cow: a long, low "mmmooooh", rising then falling.
        std::vector<float> v = voice(1.5f, [](float u) { return 92.0f + 38.0f * std::sin(kPi * std::min(1.0f, u * 1.3f)) - 10.0f * u; },
                                     380.0f, 750.0f, 0.15f, 0.22f, 0.4f);
        s.normalize(v, 0.45f);
        at(Sound::Moo) = std::move(v);
    }
    {   // A sheep: a bleating "baa-a-a", quavering.
        std::vector<float> v = voice(0.8f, [](float u) { return 340.0f * (1.0f + 0.07f * std::sin(kTwoPi * 8.5f * u * 0.8f)) * (1.0f - 0.12f * u); },
                                     900.0f, 2100.0f, 0.25f, 0.05f, 0.25f);
        s.normalize(v, 0.4f);
        at(Sound::Baa) = std::move(v);
    }
    {   // A horse: a whinny, high and trembling, falling away, then a snort.
        std::vector<float> v = voice(1.3f, [](float u) { return (950.0f - 520.0f * u) * (1.0f + 0.08f * std::sin(kTwoPi * 14.0f * u * 1.3f)); },
                                     1200.0f, 2600.0f, 0.2f, 0.06f, 0.35f);
        s.mix(v, s.noiseBurst(0.3f, 200.0f, 1400.0f, 0.01f, 0.08f), 1.35f, 0.5f);
        for (size_t i = 0; i < v.size(); ++i) v[i] *= std::min(1.0f, static_cast<float>(v.size() - i) / rate / 0.05f);
        s.normalize(v, 0.4f);
        at(Sound::Neigh) = std::move(v);
    }
    return sounds;
}

// A bird call: a few quick chirps.
std::vector<float> birdCall(Synth& s)
{
    std::vector<float> v;
    const int chirps = 2 + static_cast<int>(s.rng() % 4u);
    const float base = 2800.0f + static_cast<float>(s.rng() % 1500u);
    for (int i = 0; i < chirps; ++i) {
        const float f0 = base * (1.0f + 0.15f * s.noise());
        s.mix(v, s.tone(0.07f, f0, f0 * 1.35f, 0.005f, 0.025f), 0.09f * static_cast<float>(i), 1.0f);
    }
    s.normalize(v, 1.0f);
    return v;
}

// --- generative music ------------------------------------------------------------

enum class Timbre { Pad, Bass, Pluck, Bell, Keys };

struct Note
{
    float freq = 440.0f;
    float phase[3] = { 0.0f, 0.0f, 0.0f };
    float amp = 0.1f;
    float t = 0.0f;
    float attack = 0.01f;
    float length = 1.0f;     // seconds before the release
    float release = 0.5f;
    Timbre timbre = Timbre::Pluck;
    float pan = 0.0f;
};

float midiToHz(float m) { return 440.0f * std::pow(2.0f, (m - 69.0f) / 12.0f); }

struct Music
{
    std::vector<Note> notes;
    std::mt19937 rng{ 1977u };
    float beatTimer = 0.0f;
    int beat = 0;
    int bar = 0;
    int melodyStep = 2;

    float rnd() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng); }

    void play(float midi, float amp, float attack, float length, float release, Timbre t, float pan)
    {
        if (notes.size() >= 40) return;
        Note n;
        n.freq = midiToHz(midi);
        n.amp = amp;
        n.attack = attack;
        n.length = length;
        n.release = release;
        n.timbre = t;
        n.pan = pan;
        notes.push_back(n);
    }

    // Called once per sample. Returns the stereo sample.
    void step(float dt, float daylight, float rain, float snow, float pace, float* l, float* r)
    {
        const bool minor = rain > 0.4f || daylight < 0.3f;
        const bool wintry = snow > 0.4f;
        const float bpm = 72.0f + 42.0f * pace - 10.0f * (1.0f - daylight) - 8.0f * snow;
        const float beatLength = 60.0f / bpm / 2.0f;   // eighth notes
        beatTimer -= dt;
        if (beatTimer <= 0.0f) {
            beatTimer += beatLength;
            onEighth(minor, wintry, daylight, rain, beatLength);
            beat = (beat + 1) % 8;
            if (beat == 0) bar = (bar + 1) % 4;
        }

        float sl = 0.0f;
        float sr = 0.0f;
        for (Note& n : notes) {
            n.t += dt;
            float env = std::min(1.0f, n.t / n.attack);
            if (n.t > n.length) env *= std::exp(-(n.t - n.length) / n.release);
            float v = 0.0f;
            const float w = kTwoPi * n.freq * dt;
            switch (n.timbre) {
            case Timbre::Pad:
                n.phase[0] += w;
                n.phase[1] += w * 1.004f;
                n.phase[2] += w * 2.0f;
                v = std::sin(n.phase[0]) + std::sin(n.phase[1]) + 0.25f * std::sin(n.phase[2]);
                v *= 0.4f;
                break;
            case Timbre::Bass:
                n.phase[0] += w;
                v = std::sin(n.phase[0]) + 0.3f * std::sin(2.0f * n.phase[0]);
                env *= std::exp(-n.t * 1.5f);
                break;
            case Timbre::Pluck:
                n.phase[0] += w;
                v = std::sin(n.phase[0]) + 0.35f * std::sin(2.0f * n.phase[0]) * std::exp(-n.t * 6.0f)
                  + 0.15f * std::sin(3.0f * n.phase[0]) * std::exp(-n.t * 9.0f);
                env *= std::exp(-n.t * 2.2f);
                break;
            case Timbre::Bell:
                n.phase[0] += w;
                n.phase[1] += w * 2.76f;
                n.phase[2] += w * 5.4f;
                v = std::sin(n.phase[0]) + 0.4f * std::sin(n.phase[1]) * std::exp(-n.t * 2.0f)
                  + 0.2f * std::sin(n.phase[2]) * std::exp(-n.t * 4.0f);
                env *= std::exp(-n.t * 0.9f);
                break;
            case Timbre::Keys:
                n.phase[0] += w;
                n.phase[1] += w * 2.0f;
                v = std::sin(n.phase[0] + 0.6f * std::sin(n.phase[1]) * std::exp(-n.t * 3.0f));
                env *= std::exp(-n.t * 1.2f);
                break;
            }
            for (float& p : n.phase)
                if (p > kTwoPi * 64.0f) p -= kTwoPi * 64.0f;
            v *= env * n.amp;
            sl += v * (1.0f - 0.5f * n.pan);
            sr += v * (1.0f + 0.5f * n.pan);
        }
        notes.erase(std::remove_if(notes.begin(), notes.end(),
                                   [](const Note& n) { return n.t > n.length + n.release * 6.0f; }),
                    notes.end());
        *l = sl;
        *r = sr;
    }

    void onEighth(bool minor, bool wintry, float daylight, float rain, float eighth)
    {
        // C major (I vi IV V) by day, A minor (i VI III VII) in the rain or at night.
        static const int majorRoots[4] = { 48, 45, 41, 43 };   // C A F G
        static const int minorRoots[4] = { 45, 41, 48, 43 };   // A F C G
        static const bool majorMinorChord[4] = { false, true, false, false };
        static const bool minorMinorChord[4] = { true, false, false, false };
        const int root = minor ? minorRoots[bar] : majorRoots[bar];
        const bool minorChord = minor ? minorMinorChord[bar] : majorMinorChord[bar];
        const float barLength = eighth * 8.0f;

        if (beat == 0) {
            // Pad chord, the whole bar.
            const int third = minorChord ? 3 : 4;
            for (int k : { 0, third, 7 })
                play(static_cast<float>(root + 12 + k), 0.035f, barLength * 0.3f, barLength * 0.9f, barLength * 0.5f,
                     Timbre::Pad, (rnd() - 0.5f));
        }
        // Bass, not in the snow (sparse and quiet).
        if (!wintry && (beat == 0 || (beat == 4 && rnd() < 0.7f)))
            play(static_cast<float>(root - 12 + (beat == 4 && rnd() < 0.4f ? 7 : 0)), 0.11f, 0.01f, eighth * 3.0f,
                 eighth, Timbre::Bass, 0.0f);

        // Melody: a random walk on the pentatonic scale.
        static const int majorScale[10] = { 60, 62, 64, 67, 69, 72, 74, 76, 79, 81 };
        static const int minorScale[10] = { 57, 60, 62, 64, 67, 69, 72, 74, 76, 79 };
        float chance = wintry ? 0.16f : (minor ? 0.28f : 0.42f);
        chance *= 0.6f + 0.4f * daylight;
        if (beat % 2 == 1) chance *= 0.6f;
        if (rnd() < chance) {
            melodyStep += static_cast<int>(rnd() * 5.0f) - 2;
            melodyStep = std::max(0, std::min(9, melodyStep));
            const int note = (minor ? minorScale : majorScale)[melodyStep] + (wintry ? 12 : 0);
            const Timbre t = wintry ? Timbre::Bell : (rain > 0.4f ? Timbre::Keys : Timbre::Pluck);
            play(static_cast<float>(note), wintry ? 0.07f : 0.08f, 0.005f, eighth * 2.0f, 0.4f, t, rnd() - 0.5f);
        }
    }
};

struct Voice
{
    const std::vector<float>* data = nullptr;
    size_t pos = 0;
    size_t wait = 0;       // samples before it starts
    float left = 1.0f;
    float right = 1.0f;
};

struct Command
{
    int sound = 0;
    float volume = 1.0f;
    float pan = 0.0f;
    float delay = 0.0f;
};

} // namespace

struct Audio::Impl
{
    ma_device device{};
    bool ok = false;
    bool device_ = false;     // playing on a sound device (else: mixed offline)
    float rate = 48000.0f;
    std::vector<std::vector<float>> sounds;
    std::vector<std::vector<float>> birds;

    std::mutex mutex;
    std::vector<Command> pending;   // filled by the game, emptied by the mixer

    std::atomic<float> wind{ 0.0f };
    std::atomic<float> slither{ 0.0f };
    std::atomic<float> rain{ 0.0f };
    std::atomic<float> volume{ 0.8f };
    std::atomic<float> musicVolume{ 0.5f };
    std::atomic<float> daylight{ 1.0f };
    std::atomic<float> moodRain{ 0.0f };
    std::atomic<float> moodSnow{ 0.0f };
    std::atomic<float> pace{ 0.3f };
    Music music;
    float musicGain = 0.0f;
    std::atomic<bool> muted{ false };
    std::atomic<bool> ambience{ true };
    std::atomic<float> brook{ 0.0f };
    std::atomic<float> brookPan{ 0.0f };
    std::atomic<float> altitude{ 0.0f };
    std::atomic<float> birdPan{ 0.0f };
    std::atomic<float> rock{ 0.0f };
    float brookGain = 0.0f;
    float bkL = 0.0f, bkL2 = 0.0f, bkR = 0.0f, bkR2 = 0.0f;
    float gurgle = 0.5f;
    float bubbleTimer = 0.1f, bubblePhase = 0.0f, bubbleFreq = 800.0f, bubbleEnv = 0.0f;

    // Audio thread state.
    std::vector<Voice> voices;
    std::vector<Command> incoming;
    std::mt19937 rng{ 99u };
    float windGain = 0.0f;
    float slitherGain = 0.0f;
    float masterGain = 0.0f;
    float lpL[2] = { 0.0f, 0.0f };
    float lpR[2] = { 0.0f, 0.0f };
    float hsL = 0.0f, hsR = 0.0f, hsL2 = 0.0f, hsR2 = 0.0f;
    float lfo = 0.0f;
    float rainGain = 0.0f;
    float rlL[2] = { 0.0f, 0.0f };
    float rlR[2] = { 0.0f, 0.0f };
    float birdTimer = 6.0f;

    void start(const Command& c)
    {
        if (c.sound < 0 || c.sound >= static_cast<int>(sounds.size())) return;
        Voice v;
        v.data = &sounds[static_cast<size_t>(c.sound)];
        const float p = std::max(-1.0f, std::min(1.0f, c.pan));
        // Constant power panning.
        const float a = (p + 1.0f) * 0.25f * kPi;
        v.left = std::cos(a) * 1.4142f * c.volume;
        v.right = std::sin(a) * 1.4142f * c.volume;
        v.wait = static_cast<size_t>(std::max(0.0f, c.delay) * rate);
        // Thunder always gets a voice, even in a busy storm.
        const bool vital = c.sound == static_cast<int>(Sound::Thunder);
        if (voices.size() < 24 || (vital && voices.size() < 32)) voices.push_back(v);
    }

    void render(float* out, ma_uint32 frames)
    {
        {
            std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
            if (lock.owns_lock()) incoming.swap(pending);
        }
        for (const Command& c : incoming) start(c);
        incoming.clear();

        std::uniform_real_distribution<float> n(-1.0f, 1.0f);
        const float dt = 1.0f / rate;
        const float alt = altitude.load();
        const float targetWind = 0.5f * ((0.02f + 0.30f * std::pow(wind.load(), 1.4f)) * (1.0f + 0.9f * alt) + 0.03f * alt);
        const float rk = rock.load();
        const float targetBrook = 0.10f * brook.load();
        const float bp = std::max(-1.0f, std::min(1.0f, brookPan.load()));
        const float brookL = std::cos((bp + 1.0f) * 0.25f * kPi) * 1.4142f;
        const float brookR = std::sin((bp + 1.0f) * 0.25f * kPi) * 1.4142f;
        const float aB1 = 1.0f - std::exp(-kTwoPi * 1400.0f / rate);
        const float aB2 = 1.0f - std::exp(-kTwoPi * 300.0f / rate);
        const float targetSlither = 0.06f * slither.load();
        const float targetRain = 0.22f * rain.load();
        const float aR1 = 1.0f - std::exp(-kTwoPi * (6000.0f + 3500.0f * rk) / rate);   // on rock: brighter
        const float aR2 = 1.0f - std::exp(-kTwoPi * 500.0f / rate);
        const float targetMaster = muted.load() ? 0.0f : volume.load();
        const float targetMusic = muted.load() ? 0.0f : musicVolume.load();
        const float dl = daylight.load();
        const float mr = moodRain.load();
        const float ms = moodSnow.load();
        const float mp = pace.load();
        const float w = wind.load();
        // The wind gets brighter when it blows harder.
        const float cut = 250.0f + 1400.0f * w + 500.0f * alt;
        const float a = 1.0f - std::exp(-kTwoPi * cut / rate);
        const float aS = 1.0f - std::exp(-kTwoPi * 5000.0f / rate);
        const float aS2 = 1.0f - std::exp(-kTwoPi * 2500.0f / rate);

        // Birds, now and then (fewer when the wind blows).
        birdTimer -= static_cast<float>(frames) * dt * (1.0f - 0.7f * w);
        if (birdTimer <= 0.0f && ambience.load() && !birds.empty()) {
            birdTimer = std::uniform_real_distribution<float>(5.0f, 16.0f)(rng);
            Voice v;
            v.data = &birds[rng() % birds.size()];
            // From the side of the trees.
            const float p = std::max(-1.0f, std::min(1.0f, birdPan.load() + n(rng) * 0.35f));
            const float ang = (p + 1.0f) * 0.25f * kPi;
            v.left = std::cos(ang) * 0.12f;
            v.right = std::sin(ang) * 0.12f;
            voices.push_back(v);
        }

        for (ma_uint32 i = 0; i < frames; ++i) {
            windGain += (targetWind - windGain) * 0.0002f;
            slitherGain += (targetSlither - slitherGain) * 0.0005f;
            masterGain += (targetMaster - masterGain) * 0.001f;
            lfo += dt * 0.37f;

            // Wind: low-passed noise, a bit different on each side.
            lpL[0] += a * (n(rng) - lpL[0]);
            lpL[1] += a * (lpL[0] - lpL[1]);
            lpR[0] += a * (n(rng) - lpR[0]);
            lpR[1] += a * (lpR[0] - lpR[1]);
            const float swell = 0.8f + 0.2f * std::sin(lfo * kTwoPi);
            float l = lpL[1] * windGain * 3.0f * swell;
            float r = lpR[1] * windGain * 3.0f * (1.8f - swell);

            // Slither: soft high hiss.
            hsL += aS * (n(rng) - hsL);
            hsL2 += aS2 * (hsL - hsL2);
            hsR += aS * (n(rng) - hsR);
            hsR2 += aS2 * (hsR - hsR2);
            l += (hsL - hsL2) * slitherGain;
            r += (hsR - hsR2) * slitherGain;

            // Rain: a steady hiss, with drops ticking here and there.
            rainGain += (targetRain - rainGain) * 0.0002f;
            if (rainGain > 1e-4f) {
                float nl = n(rng);
                float nr = n(rng);
                // On rock the drops tick more, and louder.
                const float dropLimit = 0.9993f - 0.0007f * rk;
                if (n(rng) > dropLimit) nl *= 6.0f + 4.0f * rk;
                if (n(rng) > dropLimit) nr *= 6.0f + 4.0f * rk;
                rlL[0] += aR1 * (nl - rlL[0]);
                rlL[1] += aR2 * (rlL[0] - rlL[1]);
                rlR[0] += aR1 * (nr - rlR[0]);
                rlR[1] += aR2 * (rlR[0] - rlR[1]);
                l += (rlL[0] - rlL[1]) * rainGain * 2.0f;
                r += (rlR[0] - rlR[1]) * rainGain * 2.0f;
            }

            // A brook: water babbling, with bubbles now and then.
            brookGain += (targetBrook - brookGain) * 0.0003f;
            if (brookGain > 1e-4f) {
                gurgle += (n(rng) * 0.5f + 0.5f - gurgle) * 0.0008f;
                bkL += aB1 * (n(rng) - bkL);
                bkL2 += aB2 * (bkL - bkL2);
                bkR += aB1 * (n(rng) - bkR);
                bkR2 += aB2 * (bkR - bkR2);
                float b = 0.0f;
                bubbleTimer -= dt;
                if (bubbleTimer <= 0.0f) {
                    bubbleTimer = 0.04f + 0.25f * (n(rng) * 0.5f + 0.5f);
                    bubbleFreq = 500.0f + 900.0f * (n(rng) * 0.5f + 0.5f);
                    bubbleEnv = 1.0f;
                }
                if (bubbleEnv > 1e-3f) {
                    bubbleFreq *= 1.0f + 3.0f * dt;   // rising, like a bubble
                    bubblePhase += kTwoPi * bubbleFreq * dt;
                    b = std::sin(bubblePhase) * bubbleEnv * 0.25f;
                    bubbleEnv *= 1.0f - 60.0f * dt;
                }
                const float water = (0.4f + 0.9f * gurgle) * brookGain * 3.0f;
                l += ((bkL - bkL2) * water + b * brookGain * 2.0f) * brookL;
                r += ((bkR - bkR2) * water + b * brookGain * 2.0f) * brookR;
            }

            for (Voice& v : voices) {
                if (v.wait > 0) {
                    --v.wait;
                    continue;
                }
                if (v.pos >= v.data->size()) continue;
                const float s = (*v.data)[v.pos++];
                l += s * v.left;
                r += s * v.right;
            }
            musicGain += (targetMusic - musicGain) * 0.001f;
            float ml = 0.0f;
            float mr2 = 0.0f;
            if (musicGain > 1e-4f || targetMusic > 0.0f) music.step(dt, dl, mr, ms, mp, &ml, &mr2);
            // Soft clipping keeps loud moments clean.
            out[2 * i] = std::tanh(l * masterGain + ml * musicGain);
            out[2 * i + 1] = std::tanh(r * masterGain + mr2 * musicGain);
        }
        voices.erase(std::remove_if(voices.begin(), voices.end(), [](const Voice& v) { return v.pos >= v.data->size(); }),
                     voices.end());
    }
};

namespace {

void dataCallback(ma_device* device, void* output, const void* /*input*/, ma_uint32 frames)
{
    static_cast<Audio::Impl*>(device->pUserData)->render(static_cast<float*>(output), frames);
}

} // namespace

Audio::Audio() : impl_(new Impl) {}

Audio::~Audio()
{
    if (impl_->ok && impl_->device_) ma_device_uninit(&impl_->device);
}

bool Audio::initOffline(int sampleRate)
{
    impl_->rate = static_cast<float>(sampleRate);
    impl_->sounds = synthesize(impl_->rate);
    Synth s;
    s.rate = impl_->rate;
    s.rng.seed(7u);
    for (int i = 0; i < 5; ++i) impl_->birds.push_back(birdCall(s));
    impl_->voices.reserve(32);
    impl_->incoming.reserve(32);
    impl_->device_ = false;
    impl_->ok = true;
    return true;
}

void Audio::renderOffline(float* out, int frames)
{
    if (impl_->ok && !impl_->device_) impl_->render(out, static_cast<ma_uint32>(frames));
}

bool Audio::init()
{
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = 48000;
    config.dataCallback = dataCallback;
    config.pUserData = impl_.get();
    if (ma_device_init(nullptr, &config, &impl_->device) != MA_SUCCESS) {
        std::fprintf(stderr, "Snake: no sound device, playing silently.\n");
        return false;
    }
    impl_->rate = static_cast<float>(impl_->device.sampleRate);
    impl_->sounds = synthesize(impl_->rate);
    Synth s;
    s.rate = impl_->rate;
    s.rng.seed(7u);
    for (int i = 0; i < 5; ++i) impl_->birds.push_back(birdCall(s));
    impl_->voices.reserve(32);
    impl_->incoming.reserve(32);
    if (ma_device_start(&impl_->device) != MA_SUCCESS) {
        ma_device_uninit(&impl_->device);
        std::fprintf(stderr, "Snake: cannot start the sound device, playing silently.\n");
        return false;
    }
    impl_->ok = true;
    impl_->device_ = true;
    return true;
}

bool Audio::available() const { return impl_->ok; }

void Audio::play(Sound s, float volume, float pan, float delay)
{
    if (!impl_->ok) return;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (impl_->pending.size() < 32) impl_->pending.push_back(Command{ static_cast<int>(s), volume, pan, delay });
}

void Audio::setWind(float strength) { impl_->wind.store(std::max(0.0f, std::min(1.0f, strength))); }
void Audio::setSlither(float amount) { impl_->slither.store(std::max(0.0f, std::min(1.0f, amount))); }
void Audio::setRain(float amount) { impl_->rain.store(std::max(0.0f, std::min(1.0f, amount))); }
void Audio::setPlace(float brook, float brookPan, float altitude, float birdPan, float rock)
{
    impl_->brook.store(std::max(0.0f, std::min(1.0f, brook)));
    impl_->brookPan.store(brookPan);
    impl_->altitude.store(std::max(0.0f, std::min(1.0f, altitude)));
    impl_->birdPan.store(birdPan);
    impl_->rock.store(std::max(0.0f, std::min(1.0f, rock)));
}
void Audio::setAmbience(bool on) { impl_->ambience.store(on); }
void Audio::setVolume(float volume) { impl_->volume.store(std::max(0.0f, std::min(1.0f, volume))); }
void Audio::setMuted(bool muted) { impl_->muted.store(muted); }
void Audio::setMusicVolume(float volume) { impl_->musicVolume.store(std::max(0.0f, std::min(1.0f, volume))); }
void Audio::setMusicMood(float daylight, float rain, float snow, float pace)
{
    impl_->daylight.store(daylight);
    impl_->moodRain.store(rain);
    impl_->moodSnow.store(snow);
    impl_->pace.store(pace);
}

bool Audio::writeSounds(const std::string& dir)
{
    const float rate = 48000.0f;
    const std::vector<std::vector<float>> sounds = synthesize(rate);
    const char* names[] = { "eat", "golden", "mouse_caught", "mouse_appears", "bonus_appears", "bonus_gone", "death",
                            "new_best", "win", "shed", "menu_move", "menu_select", "thunder", "chirp", "hawk_cry",
                            "croak", "growl", "deer_call", "thump", "creak", "burrow", "wing_flap", "splash", "hiss",
                            "caw", "yip", "slide", "hoot", "frog_chorus", "honk", "hail", "moo", "baa", "neigh", "clink" };
    static_assert(sizeof(names) / sizeof(names[0]) == static_cast<size_t>(Sound::Count), "a name per sound");
    bool ok = true;
    for (size_t k = 0; k < sounds.size(); ++k) {
        const std::vector<float>& v = sounds[k];
        FILE* f = std::fopen((dir + "/" + names[k] + ".wav").c_str(), "wb");
        if (!f) {
            ok = false;
            continue;
        }
        auto u32 = [f](uint32_t x) { std::fwrite(&x, 4, 1, f); };
        auto u16 = [f](uint16_t x) { std::fwrite(&x, 2, 1, f); };
        const uint32_t bytes = static_cast<uint32_t>(v.size() * 2);
        std::fwrite("RIFF", 1, 4, f);
        u32(36 + bytes);
        std::fwrite("WAVEfmt ", 1, 8, f);
        u32(16);
        u16(1);
        u16(1);
        u32(static_cast<uint32_t>(rate));
        u32(static_cast<uint32_t>(rate) * 2);
        u16(2);
        u16(16);
        std::fwrite("data", 1, 4, f);
        u32(bytes);
        for (float x : v) {
            if (!std::isfinite(x)) x = 0.0f;   // never a NaN into the integer cast
            u16(static_cast<uint16_t>(static_cast<int16_t>(std::clamp(x, -1.0f, 1.0f) * 32767.0f)));
        }
        std::fclose(f);
    }
    return ok;
}

} // namespace audio
