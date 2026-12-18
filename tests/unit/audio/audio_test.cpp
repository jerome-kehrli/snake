// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Unit tests: src/audio/audio.h (the synthesized sound effects, written as WAV files, and the
// Audio object without a sound device: no device is opened, nothing is played).

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "audio/audio.h"
#include "temp_dir.h"

namespace fs = std::filesystem;

namespace {

// The file names written by Audio::writeSounds, in the order of audio::Sound.
const char* const kNames[] = { "eat", "golden", "mouse_caught", "mouse_appears", "bonus_appears", "bonus_gone",
                               "death", "new_best", "win", "shed", "menu_move", "menu_select", "thunder", "chirp",
                               "hawk_cry", "croak", "growl", "deer_call", "thump", "creak", "burrow", "wing_flap",
                               "splash", "hiss", "caw", "yip", "slide", "hoot", "frog_chorus", "honk", "hail",
                               "moo", "baa", "neigh", "clink" };
constexpr size_t kCount = static_cast<size_t>(audio::Sound::Count);
static_assert(sizeof(kNames) / sizeof(kNames[0]) == kCount, "a name per sound");

uint32_t le32(const std::vector<uint8_t>& b, size_t at)
{
    return static_cast<uint32_t>(b[at]) | (static_cast<uint32_t>(b[at + 1]) << 8)
         | (static_cast<uint32_t>(b[at + 2]) << 16) | (static_cast<uint32_t>(b[at + 3]) << 24);
}
uint16_t le16(const std::vector<uint8_t>& b, size_t at)
{
    return static_cast<uint16_t>(b[at] | (b[at + 1] << 8));
}

struct Wav
{
    std::vector<uint8_t> bytes;
    std::vector<int16_t> samples;
};

std::vector<uint8_t> readFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Every sound written once for the whole suite (the synthesis is the slow part).
class AudioSounds : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        dir_ = new TempDir;
        written_ = audio::Audio::writeSounds(dir_->path().string());
        wavs_ = new std::map<std::string, Wav>;
        for (const char* name : kNames) {
            Wav w;
            w.bytes = readFile(dir_->file(std::string(name) + ".wav"));
            if (w.bytes.size() >= 44) {
                const size_t n = (w.bytes.size() - 44) / 2;
                w.samples.resize(n);
                for (size_t i = 0; i < n; ++i) w.samples[i] = static_cast<int16_t>(le16(w.bytes, 44 + 2 * i));
            }
            (*wavs_)[name] = std::move(w);
        }
    }
    static void TearDownTestSuite()
    {
        delete wavs_;
        delete dir_;
        wavs_ = nullptr;
        dir_ = nullptr;
    }
    static const Wav& wav(const std::string& name) { return wavs_->at(name); }

    static TempDir* dir_;
    static bool written_;
    static std::map<std::string, Wav>* wavs_;
};
TempDir* AudioSounds::dir_ = nullptr;
bool AudioSounds::written_ = false;
std::map<std::string, Wav>* AudioSounds::wavs_ = nullptr;

} // namespace

TEST_F(AudioSounds, WriteSoundsSucceedsWithoutASoundDevice)
{
    EXPECT_TRUE(written_);
}

TEST_F(AudioSounds, WritesOneWavFilePerSoundAndNothingElse)
{
    size_t files = 0;
    for (const auto& e : fs::directory_iterator(dir_->path())) {
        ++files;
        EXPECT_EQ(e.path().extension(), ".wav") << e.path();
    }
    EXPECT_EQ(files, kCount);
    for (const char* name : kNames) EXPECT_TRUE(fs::exists(dir_->file(std::string(name) + ".wav"))) << name;
}

TEST_F(AudioSounds, HeadersAreCanonicalPcm16MonoAt48kHz)
{
    for (const char* name : kNames) {
        const std::vector<uint8_t>& b = wav(name).bytes;
        ASSERT_GE(b.size(), 44u) << name;
        EXPECT_EQ(std::memcmp(b.data(), "RIFF", 4), 0) << name;
        EXPECT_EQ(le32(b, 4), b.size() - 8) << name;
        EXPECT_EQ(std::memcmp(b.data() + 8, "WAVEfmt ", 8), 0) << name;
        EXPECT_EQ(le32(b, 16), 16u) << name;        // fmt chunk size
        EXPECT_EQ(le16(b, 20), 1u) << name;         // PCM
        EXPECT_EQ(le16(b, 22), 1u) << name;         // mono
        EXPECT_EQ(le32(b, 24), 48000u) << name;     // sample rate
        EXPECT_EQ(le32(b, 28), 96000u) << name;     // byte rate
        EXPECT_EQ(le16(b, 32), 2u) << name;         // block align
        EXPECT_EQ(le16(b, 34), 16u) << name;        // bits per sample
        EXPECT_EQ(std::memcmp(b.data() + 36, "data", 4), 0) << name;
        EXPECT_EQ(le32(b, 40), b.size() - 44) << name;
        EXPECT_EQ((b.size() - 44) % 2, 0u) << name;
    }
}

TEST_F(AudioSounds, EverySoundHasASaneLength)
{
    for (const char* name : kNames) {
        const double seconds = static_cast<double>(wav(name).samples.size()) / 48000.0;
        EXPECT_GE(seconds, 0.02) << name;   // at least 20 ms
        EXPECT_LE(seconds, 10.0) << name;   // a sound effect, not a song
    }
}

TEST_F(AudioSounds, UiSoundsAreShort)
{
    EXPECT_LE(wav("menu_move").samples.size(), 48000u / 2);
    EXPECT_LE(wav("menu_select").samples.size(), 48000u);
    EXPECT_LE(wav("eat").samples.size(), 48000u);
}

TEST_F(AudioSounds, NoSoundIsSilent)
{
    for (const char* name : kNames) {
        const std::vector<int16_t>& s = wav(name).samples;
        int peak = 0;
        double energy = 0.0;
        for (int16_t x : s) {
            peak = std::max(peak, std::abs(static_cast<int>(x)));
            energy += static_cast<double>(x) * x;
        }
        const double rms = s.empty() ? 0.0 : std::sqrt(energy / static_cast<double>(s.size()));
        EXPECT_GT(peak, 32767 / 50) << name;   // above -34 dBFS
        EXPECT_GT(rms, 30.0) << name;
    }
}

TEST_F(AudioSounds, SamplesStayInTheInt16RangeAndAreSymmetric)
{
    // The writer scales [-1, 1] to [-32767, 32767]: -32768 would mean an
    // out-of-range (or NaN converted) sample.
    for (const char* name : kNames) {
        for (int16_t x : wav(name).samples) {
            ASSERT_GE(x, -32767) << name;
            ASSERT_LE(x, 32767) << name;
        }
    }
}

TEST_F(AudioSounds, SoundsAreNotHeavilyClipped)
{
    // Samples beyond [-1, 1] (or infinite) are clamped to full scale when
    // written: a sound that saturates for a long stretch was out of range.
    for (const char* name : kNames) {
        const std::vector<int16_t>& s = wav(name).samples;
        size_t clipped = 0;
        for (int16_t x : s)
            if (x >= 32767 || x <= -32767) ++clipped;
        EXPECT_LE(clipped, s.size() / 100) << name;   // at most 1 %
    }
}

TEST_F(AudioSounds, SoundsHaveNoDcOffset)
{
    for (const char* name : kNames) {
        const std::vector<int16_t>& s = wav(name).samples;
        double sum = 0.0;
        for (int16_t x : s) sum += x;
        const double mean = s.empty() ? 0.0 : sum / static_cast<double>(s.size());
        EXPECT_LT(std::abs(mean), 32767.0 * 0.05) << name;
    }
}

TEST_F(AudioSounds, SoundsFadeOutAtTheEnd)
{
    // No click when a sound stops: the very last samples are quiet.
    for (const char* name : kNames) {
        const std::vector<int16_t>& s = wav(name).samples;
        ASSERT_FALSE(s.empty()) << name;
        EXPECT_LT(std::abs(static_cast<int>(s.back())), 32767 / 4) << name;
    }
}

TEST_F(AudioSounds, SoundsAreDistinct)
{
    for (size_t i = 0; i < kCount; ++i)
        for (size_t j = i + 1; j < kCount; ++j)
            EXPECT_NE(wav(kNames[i]).samples, wav(kNames[j]).samples) << kNames[i] << " " << kNames[j];
}

TEST_F(AudioSounds, HailDrumsForTwoSecondsAndLoopsWithoutAClick)
{
    // Played again and again while it hails, overlapping: two seconds of
    // ticks, soft at both ends, busy all along (no long silence).
    const std::vector<int16_t>& s = wav("hail").samples;
    ASSERT_EQ(s.size(), 96000u);
    EXPECT_LT(std::abs(static_cast<int>(s.front())), 300);
    EXPECT_LT(std::abs(static_cast<int>(s.back())), 300);
    int peak = 0;
    for (int16_t v : s) peak = std::max(peak, std::abs(static_cast<int>(v)));
    for (size_t at = 24000; at + 4800 < 72000; at += 4800) {
        int local = 0;
        for (size_t i = at; i < at + 4800; ++i) local = std::max(local, std::abs(static_cast<int>(s[i])));
        EXPECT_GT(local, peak / 8) << at;   // a tick every tenth of a second at least
    }
}

TEST_F(AudioSounds, ThunderIsAudibleOnSmallSpeakers)
{
    // Laptop speakers hardly play anything below about 150 Hz: most of the
    // thunder's energy must be above that, not only a deep rumble.
    const std::vector<int16_t>& s = wav("thunder").samples;
    ASSERT_GT(s.size(), 48000u * 3);
    const float a = 1.0f - std::exp(-2.0f * 3.14159265f * 150.0f / 48000.0f);
    float lp1 = 0.0f, lp2 = 0.0f;
    double total = 0.0, high = 0.0;
    for (int16_t v : s) {
        const float x = static_cast<float>(v);
        lp1 += a * (x - lp1);
        lp2 += a * (lp1 - lp2);
        total += static_cast<double>(x) * x;
        high += static_cast<double>(x - lp2) * (x - lp2);
    }
    EXPECT_GT(high / total, 0.4);
    // It keeps rolling: still clearly loud two seconds in.
    double late = 0.0;
    for (size_t i = 96000; i < 96000 + 19200; ++i) late += static_cast<double>(s[i]) * s[i];
    EXPECT_GT(std::sqrt(late / 19200.0), 1000.0);
}

TEST(Audio, SynthesisIsDeterministic)
{
    TempDir a, b;
    ASSERT_TRUE(audio::Audio::writeSounds(a.path().string()));
    ASSERT_TRUE(audio::Audio::writeSounds(b.path().string()));
    for (const char* name : { "eat", "thunder", "chirp", "win" }) {
        const std::string file = std::string(name) + ".wav";
        EXPECT_EQ(readFile(a.file(file)), readFile(b.file(file))) << name;
    }
}

TEST(Audio, WriteSoundsFailsWhenTheFolderDoesNotExist)
{
    TempDir dir;
    EXPECT_FALSE(audio::Audio::writeSounds(dir.file("missing/folder")));
    EXPECT_FALSE(fs::exists(dir.file("missing")));
}

TEST(Audio, NotAvailableBeforeInit)
{
    audio::Audio a;
    EXPECT_FALSE(a.available());
}

TEST(Audio, PlayWithoutADeviceIsANoOp)
{
    audio::Audio a;
    for (size_t k = 0; k < kCount; ++k) a.play(static_cast<audio::Sound>(k), 1.0f, -1.0f, 0.5f);
    // Far more than the command queue holds: still nothing queued nor played.
    for (int i = 0; i < 100; ++i) a.play(audio::Sound::Eat);
    EXPECT_FALSE(a.available());
}

TEST(Audio, SettersAcceptOutOfRangeValuesWithoutADevice)
{
    audio::Audio a;
    for (float v : { -10.0f, -1.0f, 0.0f, 0.5f, 1.0f, 10.0f, NAN, INFINITY }) {
        a.setWind(v);
        a.setSlither(v);
        a.setRain(v);
        a.setVolume(v);
        a.setMusicVolume(v);
        a.setPlace(v, v, v, v, v);
        a.setMusicMood(v, v, v, v);
    }
    a.setAmbience(false);
    a.setAmbience(true);
    a.setMuted(true);
    a.setMuted(false);
    EXPECT_FALSE(a.available());
}

TEST(Audio, ManyObjectsCanBeCreatedAndDestroyedWithoutInit)
{
    for (int i = 0; i < 10; ++i) {
        auto a = std::make_unique<audio::Audio>();
        a->setMuted(true);
        EXPECT_FALSE(a->available());
    }
}
