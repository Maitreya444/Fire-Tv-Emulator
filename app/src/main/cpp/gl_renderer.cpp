#include "gl_renderer.h"

#include "khel/log.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace khel::android {
namespace {

const char* const kVertex = R"(
attribute vec2 a_pos;
uniform vec2 u_tex_size;   // texture size in texels
varying vec2 v_pos;        // where on the picture, in texels, plus a half
void main() {
    // Texture row 0 is the top of the picture, so flip Y.
    v_pos = vec2((a_pos.x + 1.0) * 0.5, (1.0 - a_pos.y) * 0.5) * u_tex_size + 0.5;
    gl_Position = vec4(a_pos, 0.0, 1.0);
}
)";

// highp matters: texel positions up to 512 need more precision than mediump has.
const char* const kHeader = R"(
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
uniform sampler2D u_tex;
uniform vec2 u_texel;      // 1 / texture size
uniform vec2 u_origin;     // takes the half in v_pos off again
varying vec2 v_pos;
)";

// XRGB8888 pictures have their colours in the order B, G, R.
const char* const kColoursAsIs = "#define COLOUR(c) (c)\n";
const char* const kColoursSwapped = "#define COLOUR(c) vec4((c).bgr, 1.0)\n";

const char* const kSmooth = R"(
void main() { gl_FragColor = COLOUR(texture2D(u_tex, v_pos * u_texel + u_origin)); }
)";

// Sharp bilinear: scale each texel up by a whole number with "nearest", then
// blend only the thin seam between texels. Pixels look crisp and equal-sized
// at any stretch. floor(v_pos) is the closest edge between two texels: near it we
// move across `scale` times faster; everywhere else we stay on a texel's centre.
//
// This runs for every pixel of the screen, so it is written for the stick's GPU:
// no work that the vertex shader can do, and a clamp to 0..1, which is free there
// (other limits aren't). It takes 1.7 ms a picture; the obvious way took 3.6 ms.
const char* const kCrisp = R"(
uniform vec2 u_scale;      // whole screen pixels per texel, at least 1
uniform vec2 u_offset;     // (1 - scale) / 2
void main() {
    vec2 edge = floor(v_pos);
    vec2 across = clamp((v_pos - edge) * u_scale + u_offset, 0.0, 1.0);
    gl_FragColor = COLOUR(texture2D(u_tex, (edge + across) * u_texel + u_origin));
}
)";

// A picture is uploaded in strips of this size. The Fire TV Stick's PowerVR
// driver copies small pieces itself, but hands big ones to the GPU and waits:
// a whole NES picture took 3.5 ms that way, three strips take 1.3 ms. Only used
// when SharedTexture isn't possible, which is quicker still.
constexpr std::size_t kUploadStripBytes = 40 * 1024;

GLuint compile(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char text[512] = {};
        glGetShaderInfoLog(shader, sizeof text, nullptr, text);
        KHEL_LOGE("shader: %s", text);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

}  // namespace

GlRenderer::Program GlRenderer::build(const char* fragment_body, PixelFormat format) {
    Program p;
    const char* colours = format == PixelFormat::XRGB8888 ? kColoursSwapped : kColoursAsIs;
    const std::string fragment = std::string(kHeader) + colours + fragment_body;
    const GLuint vs = compile(GL_VERTEX_SHADER, kVertex);
    const GLuint fs = compile(GL_FRAGMENT_SHADER, fragment.c_str());
    if (!vs || !fs) return p;
    p.id = glCreateProgram();
    glAttachShader(p.id, vs);
    glAttachShader(p.id, fs);
    glLinkProgram(p.id);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p.id, GL_LINK_STATUS, &ok);
    if (!ok) {
        KHEL_LOGE("shader program failed to link");
        glDeleteProgram(p.id);
        p.id = 0;
        return p;
    }
    p.pos = glGetAttribLocation(p.id, "a_pos");
    p.tex = glGetUniformLocation(p.id, "u_tex");
    p.tex_size = glGetUniformLocation(p.id, "u_tex_size");
    p.texel = glGetUniformLocation(p.id, "u_texel");
    p.origin = glGetUniformLocation(p.id, "u_origin");
    p.scale = glGetUniformLocation(p.id, "u_scale");
    p.offset = glGetUniformLocation(p.id, "u_offset");
    return p;
}

void GlRenderer::init() {
    crisp_program_ = smooth_program_ = {};  // built with the first picture, for its format
    for (SharedTexture& shared : shared_) shared.release();
    glGenTextures(static_cast<GLsizei>(kTextures), textures_.data());
    for (const GLuint texture : textures_) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    static const GLfloat kQuad[] = {-1, -1, 1, -1, -1, 1, 1, 1};  // triangle strip
    glGenBuffers(1, &quad_);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glBufferData(GL_ARRAY_BUFFER, sizeof kQuad, kQuad, GL_STATIC_DRAW);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    tex_w_ = tex_h_ = 0;
    uploaded_serial_ = 0;
    has_texture_data_ = false;
}

void GlRenderer::resize(int width, int height) {
    screen_w_ = width;
    screen_h_ = height;
}

void GlRenderer::allocate_textures(const FrameView& frame) {
    use_shared_ = true;
    for (std::size_t i = 0; i < kTextures && use_shared_; ++i) {
        glBindTexture(GL_TEXTURE_2D, textures_[i]);
        use_shared_ = shared_[i].attach_to_bound_texture(frame.width, frame.height, frame.format);
    }
    if (!use_shared_) {
        const bool rgba = frame.format == PixelFormat::XRGB8888;
        const GLenum format = rgba ? GL_RGBA : GL_RGB;
        for (std::size_t i = 0; i < kTextures; ++i) {
            shared_[i].release();
            glBindTexture(GL_TEXTURE_2D, textures_[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(format), static_cast<GLsizei>(frame.width),
                         static_cast<GLsizei>(frame.height), 0, format,
                         rgba ? GL_UNSIGNED_BYTE : GL_UNSIGNED_SHORT_5_6_5, nullptr);
        }
    }
    tex_w_ = frame.width;
    tex_h_ = frame.height;
    if (!crisp_program_.id || frame.format != tex_format_) {
        glDeleteProgram(crisp_program_.id);
        glDeleteProgram(smooth_program_.id);
        crisp_program_ = build(kCrisp, frame.format);
        smooth_program_ = build(kSmooth, frame.format);
    }
    tex_format_ = frame.format;
    KHEL_LOGI("picture: %ux%u, %s", tex_w_, tex_h_, use_shared_ ? "shared memory" : "copied by the driver");
}

void GlRenderer::upload(const FrameView& frame) {
    if (frame.width != tex_w_ || frame.height != tex_h_ || frame.format != tex_format_) allocate_textures(frame);
    current_ = (current_ + 1) % kTextures;
    if (!use_shared_ || !shared_[current_].write(frame)) {
        const bool rgba = frame.format == PixelFormat::XRGB8888;
        const GLenum format = rgba ? GL_RGBA : GL_RGB;
        const GLenum type = rgba ? GL_UNSIGNED_BYTE : GL_UNSIGNED_SHORT_5_6_5;
        const auto w = static_cast<GLsizei>(frame.width);
        const auto h = static_cast<GLsizei>(frame.height);
        glPixelStorei(GL_UNPACK_ALIGNMENT, rgba ? 4 : 2);  // rows are tightly packed
        glBindTexture(GL_TEXTURE_2D, textures_[current_]);
        const std::size_t row_bytes = frame.width * (rgba ? 4u : 2u);
        const GLsizei strip = std::max<GLsizei>(1, static_cast<GLsizei>(kUploadStripBytes / row_bytes));
        for (GLsizei y = 0; y < h; y += strip) {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y, w, std::min(strip, h - y), format, type,
                            frame.data + static_cast<std::size_t>(y) * row_bytes);
        }
    }
    uploaded_serial_ = frame.serial;
    has_texture_data_ = true;
}

void GlRenderer::draw(const FrameView& frame, const Rect& vp) {
    glViewport(0, 0, screen_w_, screen_h_);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (frame.data && frame.serial != uploaded_serial_) upload(frame);
    if (!has_texture_data_) return;

    const Program& p = crisp_ ? crisp_program_ : smooth_program_;
    if (!p.id) return;
    // GL measures y from the bottom; our Rect measures from the top.
    glViewport(vp.x, screen_h_ - (vp.y + vp.height), vp.width, vp.height);
    glUseProgram(p.id);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textures_[current_]);
    const auto tex_w = static_cast<float>(tex_w_), tex_h = static_cast<float>(tex_h_);
    glUniform1i(p.tex, 0);
    glUniform2f(p.tex_size, tex_w, tex_h);
    glUniform2f(p.texel, 1.0f / tex_w, 1.0f / tex_h);
    glUniform2f(p.origin, -0.5f / tex_w, -0.5f / tex_h);
    if (crisp_) {
        const float scale_x = std::max(1.0f, std::floor(static_cast<float>(vp.width) / tex_w));
        const float scale_y = std::max(1.0f, std::floor(static_cast<float>(vp.height) / tex_h));
        glUniform2f(p.scale, scale_x, scale_y);
        glUniform2f(p.offset, 0.5f - 0.5f * scale_x, 0.5f - 0.5f * scale_y);
    }
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glEnableVertexAttribArray(static_cast<GLuint>(p.pos));
    glVertexAttribPointer(static_cast<GLuint>(p.pos), 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

}  // namespace khel::android
