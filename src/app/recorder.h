// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// Records a video of the game: frames read back from the GPU without
// stalling it (two pixel buffers, one frame behind), piped to ffmpeg, which
// encodes them while the next ones are drawn; the sound, mixed offline in
// step with the frames, is kept on the side and put in at the end.
//
// For YouTube: H.264 (High profile, 4:2:0, BT.709, a key frame every half
// second), AAC 48 kHz stereo, in MP4 with its index at the front.

#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "render/gl.h"
#include "render/shader.h"

namespace app {

class VideoRecorder
{
public:
    struct Settings
    {
        std::string path;           // .mp4 (the container follows the extension)
        int width = 1920;
        int height = 1080;
        int fps = 60;
        int sampleRate = 48000;
        std::string encoder = "x264";   // x264 (CPU, best quality) or vaapi (the GPU's encoder)
        int crf = 18;                   // quality: 18 is visually lossless
        std::string preset = "medium";  // x264 speed / size trade-off
        std::string ffmpeg = "ffmpeg";
    };

    ~VideoRecorder();
    // Starts ffmpeg. False (and a message) if it cannot.
    bool open(const Settings& s);
    // The frame drawn in `fbo` (RGBA, width x height).
    void frame(GLuint fbo);
    // Stereo samples, interleaved.
    void sound(const float* samples, int frames);
    // Ends the video and puts the sound in. False if anything failed.
    bool close();

    int framesWritten() const { return written_; }

private:
    void writeOldest();
    void convert(GLuint fbo);   // flipped, to YUV 4:2:0 (BT.709), on the GPU

    Settings s_;
    FILE* video_ = nullptr;      // ffmpeg's input
    FILE* audio_ = nullptr;      // raw sound, on the side
    std::string videoTmp_, audioTmp_;
    GLuint pbo_[2] = { 0, 0 };
    GLuint srcFbo_ = 0, srcTex_ = 0, yuvFbo_ = 0, yuvTex_ = 0, vao_ = 0;
    render::Shader yuv_;
    int next_ = 0;
    int pending_ = 0;            // frames read back, not yet written
    int written_ = 0;
    bool failed_ = false;
    std::vector<int16_t> pcm_;
};

} // namespace app
