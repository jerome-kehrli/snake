// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <memory>
#include <string>

namespace audio {

enum class Sound
{
    Eat,           // crunch
    Golden,        // chime
    MouseCaught,   // squeak and crunch
    MouseAppears,  // squeaks
    BonusAppears,  // sparkle
    BonusGone,     // soft "pfff"
    Death,         // hiss
    NewBest,       // short fanfare
    Win,           // longer fanfare
    Shed,          // rustle of old skin
    MenuMove,      // tick
    MenuSelect,    // two tones
    Thunder,       // crack and rumble
    Chirp,         // a small bird
    HawkCry,       // high and far away
    Croak,         // a frog
    Growl,         // a bear
    DeerCall,      // a deer barks
    Thump,         // a rabbit thumps the ground
    Creak,         // a wooden ladder
    Burrow,        // earth crumbling: a mouse or a frog comes out, or goes back
    WingFlap,      // the eagle's wings
    Splash,        // into a puddle
    Hiss,          // the snake, when a bear comes close
    Caw,           // a crow
    Yip,           // a fox
    Slide,         // sliding onto the ice
    Hoot,          // an owl, at night
    FrogChorus,    // frogs croaking together, on rainy nights
    Honk,          // a skein of geese, far up
    Hail,          // hail drumming on the ground and the walls (played again and again while it hails)
    Moo,           // a cow in its paddock
    Baa,           // a sheep
    Neigh,         // a horse in the meadow
    Clink,         // a grapnel catching on a rim
    Count
};

// Every sound is synthesized when the game starts: there is no sound file to
// ship. The music is composed on the fly: chords, a bass and a melody, in a
// scale and with instruments that follow the weather and the time of day. Mixing runs on the audio thread (miniaudio); the game only sends
// commands. Without a sound device the game simply stays silent.
class Audio
{
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    bool init();
    // No sound device: the sound is mixed on demand by renderOffline() (to
    // record a video: the same sound, in step with the frames).
    bool initOffline(int sampleRate = 48000);
    // Interleaved stereo, `frames` frames (offline only).
    void renderOffline(float* out, int frames);
    // Writes every sound effect as a WAV file into `dir` (to listen to them
    // on their own). Returns false if a file could not be written.
    static bool writeSounds(const std::string& dir);
    bool available() const;

    // pan: -1 left .. 1 right. delay: seconds before it starts.
    void play(Sound s, float volume = 1.0f, float pan = 0.0f, float delay = 0.0f);
    void setWind(float strength);    // 0..1, the wind in the grass
    void setSlither(float amount);   // 0..1, the snake sliding on the grass
    void setRain(float amount);      // 0..1, the rain
    void setAmbience(bool on);       // birds
    // The place around the camera: a brook near the water (0..1, and its
    // side -1..1), the wind louder high up (0..1), the side of the trees for
    // the birds (-1..1), the rain on rock rather than grass (0..1).
    void setPlace(float brook, float brookPan, float altitude, float birdPan, float rock);
    void setVolume(float volume);    // 0..1, sound effects and ambience
    void setMusicVolume(float volume);  // 0..1, the music
    // The music follows the game: daylight (1 day, 0 night), rain, snow
    // (0..1), and the pace (0..1, the snake's speed).
    void setMusicMood(float daylight, float rain, float snow, float pace);
    void setMuted(bool muted);

    struct Impl;   // public for the audio thread callback, defined in audio.cpp

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace audio
