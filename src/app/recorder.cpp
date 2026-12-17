// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#include "app/recorder.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>

#if defined(_WIN32)
#define popen _popen
#define pclose _pclose
#endif

namespace app {

namespace {

// From the frame (bottom row first) to the planes of a yuv420p image (top
// row first: Y, then U, then V), all in one 8-bit texture W wide and 1.5 H
// high, read back in one go: a U or V row is half as wide, so two of them
// fill a row of the texture. BT.709, limited range ("TV"), as the encoders
// and YouTube expect; the colour of each 2 x 2 block is the average.
const char* const kYuvVertex = R"GLSL(#version 330 core
void main()
{
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    gl_Position = vec4(p, 0.0, 1.0);
}
)GLSL";

const char* const kYuvFragment = R"GLSL(#version 330 core
uniform sampler2D uSource;
uniform vec2 uSize;
out vec4 fragColor;
int H = int(uSize.y + 0.5);
// A pixel of the picture, counted from its top row.
vec3 px(ivec2 p) { return texelFetch(uSource, ivec2(p.x, H - 1 - p.y), 0).rgb; }
void main()
{
    ivec2 c = ivec2(gl_FragCoord.xy);
    int W = int(uSize.x + 0.5);
    float v;
    if (c.y < H) {
        v = 16.0 + 219.0 * dot(px(c), vec3(0.2126, 0.7152, 0.0722));
    } else {
        int r = c.y - H;
        bool isV = r >= H / 4;
        if (isV) r -= H / 4;
        int k = r * W + c.x;
        ivec2 q = 2 * ivec2(k % (W / 2), k / (W / 2));
        vec3 s = 0.25 * (px(q) + px(q + ivec2(1, 0)) + px(q + ivec2(0, 1)) + px(q + ivec2(1, 1)));
        v = isV ? 128.0 + 224.0 * dot(s, vec3(0.5, -0.4542, -0.0458))
                : 128.0 + 224.0 * dot(s, vec3(-0.1146, -0.3854, 0.5));
    }
    fragColor = vec4(v / 255.0, 0.0, 0.0, 1.0);
}
)GLSL";

std::string shellQuote(const std::string& s)
{
#if defined(_WIN32)
    return "\"" + s + "\"";
#else
    std::string out = "'";
    for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
#endif
}

} // namespace

VideoRecorder::~VideoRecorder()
{
    if (video_ || audio_) close();
}

bool VideoRecorder::open(const Settings& s)
{
    s_ = s;
    videoTmp_ = s.path + ".video.mkv";
    audioTmp_ = s.path + ".sound.raw";
    if (s.width % 2 != 0 || s.height % 4 != 0) {
        std::fprintf(stderr, "Snake: the video size must be even, and its height a multiple of 4\n");
        return false;
    }
    const std::string size = std::to_string(s.width) + "x" + std::to_string(s.height);
    std::string cmd = shellQuote(s.ffmpeg) + " -y -loglevel error -nostats";
    std::string codec;
    if (s.encoder == "vaapi" || s.encoder == "vaapi-hevc") {
        // The graphics card's encoder: H.264, or HEVC (smaller files).
        const bool hevc = s.encoder == "vaapi-hevc";
        cmd += " -vaapi_device /dev/dri/renderD128";
        codec = std::string(" -vf format=nv12,hwupload -c:v ") + (hevc ? "hevc_vaapi -profile:v main -tag:v hvc1" : "h264_vaapi -profile:v high")
              + " -rc_mode CQP -qp " + std::to_string(s.crf);
    } else if (s.encoder == "x265") {
        codec = " -c:v libx265 -preset " + s.preset + " -crf " + std::to_string(s.crf) + " -tag:v hvc1 -x265-params log-level=error";
    } else {
        codec = " -c:v libx264 -preset " + s.preset + " -crf " + std::to_string(s.crf) + " -profile:v high";
    }
    // The frames come ready to encode: flipped and in YUV, done on the GPU.
    cmd += " -f rawvideo -pix_fmt yuv420p -color_range tv -colorspace bt709 -s " + size + " -framerate " + std::to_string(s.fps) + " -i -" + codec
         + " -g " + std::to_string(s.fps / 2) + " -bf 2 -color_primaries bt709 -color_trc bt709 -colorspace bt709 "
         + shellQuote(videoTmp_);
    video_ = popen(cmd.c_str(), "w");
    if (!video_) {
        std::fprintf(stderr, "Snake: cannot start ffmpeg (%s)\n", s.ffmpeg.c_str());
        return false;
    }
    audio_ = std::fopen(audioTmp_.c_str(), "wb");
    if (!audio_) {
        std::fprintf(stderr, "Snake: cannot write %s\n", audioTmp_.c_str());
        return false;
    }
    // The conversion pass, and what it needs.
    try {
        yuv_.build("video", kYuvVertex, kYuvFragment);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Snake: %s\n", e.what());
        return false;
    }
    glGenVertexArrays(1, &vao_);
    auto target = [](GLuint& fbo, GLuint& tex, GLint format, GLenum layout, int w, int h) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, layout, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return ok;
    };
    if (!target(srcFbo_, srcTex_, GL_RGBA8, GL_RGBA, s.width, s.height)
        || !target(yuvFbo_, yuvTex_, GL_R8, GL_RED, s.width, s.height * 3 / 2)) {
        std::fprintf(stderr, "Snake: cannot make the video buffers\n");
        return false;
    }
    const GLsizeiptr bytes = static_cast<GLsizeiptr>(s.width) * s.height * 3 / 2;
    glGenBuffers(2, pbo_);
    for (GLuint b : pbo_) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, b);
        glBufferData(GL_PIXEL_PACK_BUFFER, bytes, nullptr, GL_STREAM_READ);
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    return true;
}

void VideoRecorder::frame(GLuint fbo)
{
    if (!video_ || failed_) return;
    // The GPU copies this frame into a buffer on its own; the one before,
    // read back since, is handed to ffmpeg meanwhile.
    if (pending_ == 2) writeOldest();
    convert(fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, yuvFbo_);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo_[next_]);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, s_.width, s_.height * 3 / 2, GL_RED, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    next_ = 1 - next_;
    ++pending_;
}

void VideoRecorder::convert(GLuint fbo)
{
    // The frame into a texture (the game draws into a renderbuffer), then the
    // planes drawn from it.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, srcFbo_);
    glBlitFramebuffer(0, 0, s_.width, s_.height, 0, 0, s_.width, s_.height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, yuvFbo_);
    glViewport(0, 0, s_.width, s_.height * 3 / 2);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    yuv_.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, srcTex_);
    yuv_.set("uSource", 0);
    yuv_.set("uSize", glm::vec2(static_cast<float>(s_.width), static_cast<float>(s_.height)));
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void VideoRecorder::writeOldest()
{
    // The oldest of the two is the one the next frame goes into.
    const size_t bytes = static_cast<size_t>(s_.width) * static_cast<size_t>(s_.height) * 3 / 2;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo_[next_]);
    const void* data = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(bytes), GL_MAP_READ_BIT);
    if (!data || std::fwrite(data, 1, bytes, video_) != bytes) {
        std::fprintf(stderr, "Snake: the video could not be written (ffmpeg stopped?)\n");
        failed_ = true;
    } else {
        ++written_;
    }
    if (data) glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    --pending_;
}

void VideoRecorder::sound(const float* samples, int frames)
{
    if (!audio_) return;
    pcm_.resize(static_cast<size_t>(frames) * 2);
    for (size_t i = 0; i < pcm_.size(); ++i) {
        float v = samples[i];
        if (!std::isfinite(v)) v = 0.0f;
        pcm_[i] = static_cast<int16_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f));
    }
    std::fwrite(pcm_.data(), sizeof(int16_t), pcm_.size(), audio_);
}

bool VideoRecorder::close()
{
    bool ok = !failed_;
    if (video_) {
        // The frames still in the buffers: the older one (where the next
        // frame would go), then the last one.
        while (pending_ > 0 && !failed_) {
            if (pending_ == 1) next_ = 1 - next_;
            writeOldest();
        }
        ok = pclose(video_) == 0 && ok;
        video_ = nullptr;
    }
    if (pbo_[0]) glDeleteBuffers(2, pbo_);
    pbo_[0] = pbo_[1] = 0;
    if (srcFbo_) glDeleteFramebuffers(1, &srcFbo_);
    if (yuvFbo_) glDeleteFramebuffers(1, &yuvFbo_);
    if (srcTex_) glDeleteTextures(1, &srcTex_);
    if (yuvTex_) glDeleteTextures(1, &yuvTex_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    srcFbo_ = yuvFbo_ = srcTex_ = yuvTex_ = vao_ = 0;
    if (audio_) {
        std::fclose(audio_);
        audio_ = nullptr;
    }
    if (ok) {
        // The sound goes in, as AAC; the index at the front (quick to start
        // playing, and what YouTube likes).
        const std::string cmd = shellQuote(s_.ffmpeg) + " -y -loglevel error -i " + shellQuote(videoTmp_)
            + " -f s16le -ar " + std::to_string(s_.sampleRate) + " -ac 2 -i " + shellQuote(audioTmp_)
            + " -map 0:v -map 1:a -c:v copy -c:a aac -b:a 320k -ar " + std::to_string(s_.sampleRate)
            + " -shortest -movflags +faststart " + shellQuote(s_.path);
        ok = std::system(cmd.c_str()) == 0;
        if (!ok) std::fprintf(stderr, "Snake: putting the sound in failed\n");
    }
    std::error_code ec;
    std::filesystem::remove(videoTmp_, ec);
    std::filesystem::remove(audioTmp_, ec);
    return ok;
}

} // namespace app
