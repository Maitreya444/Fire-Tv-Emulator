#include "gl_renderer.h"

#include "khel/log.h"

#include <string>

namespace khel::android {
namespace {

const char* const kVertex = R"(
attribute vec2 a_pos;
uniform vec2 u_uv_max;
varying vec2 v_uv;
void main() {
    // Texture row 0 is the top of the picture, so flip Y.
    v_uv = vec2((a_pos.x + 1.0) * 0.5, (1.0 - a_pos.y) * 0.5) * u_uv_max;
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
uniform float u_swap;      // 1.0 when the texture holds B,G,R (XRGB8888)
uniform vec2 u_tex_size;   // texture size in texels
uniform vec2 u_out_size;   // viewport size in screen pixels
varying vec2 v_uv;
vec4 fix(vec4 c) { return mix(c, c.bgra, u_swap); }
)";

const char* const kSmooth = R"(
void main() { gl_FragColor = vec4(fix(texture2D(u_tex, v_uv)).rgb, 1.0); }
)";

// Sharp bilinear: scale each texel up by a whole number with "nearest", then
// blend only the thin seam between texels. Pixels look crisp and equal-sized
// at any stretch.
const char* const kCrisp = R"(
void main() {
    vec2 texel = v_uv * u_tex_size;
    vec2 scale = max(floor(u_out_size / u_tex_size), vec2(1.0));
    vec2 base = floor(texel);
    vec2 offset = fract(texel) - 0.5;
    vec2 region = 0.5 - 0.5 / scale;
    vec2 f = (offset - clamp(offset, -region, region)) * scale + 0.5;
    gl_FragColor = vec4(fix(texture2D(u_tex, (base + f) / u_tex_size)).rgb, 1.0);
}
)";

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

GlRenderer::Program GlRenderer::build(const char* fragment_body) {
    Program p;
    std::string fragment = std::string(kHeader) + fragment_body;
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
    p.swap = glGetUniformLocation(p.id, "u_swap");
    p.tex_size = glGetUniformLocation(p.id, "u_tex_size");
    p.out_size = glGetUniformLocation(p.id, "u_out_size");
    p.uv_max = glGetUniformLocation(p.id, "u_uv_max");
    return p;
}

bool GlRenderer::init() {
    crisp_program_ = build(kCrisp);
    smooth_program_ = build(kSmooth);

    glGenTextures(1, &texture_);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    static const GLfloat kQuad[] = {-1, -1, 1, -1, -1, 1, 1, 1};  // triangle strip
    glGenBuffers(1, &quad_);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glBufferData(GL_ARRAY_BUFFER, sizeof kQuad, kQuad, GL_STATIC_DRAW);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    tex_w_ = tex_h_ = 0;
    uploaded_serial_ = 0;
    has_texture_data_ = false;
    return crisp_program_.id != 0 && smooth_program_.id != 0;
}

void GlRenderer::resize(int width, int height) {
    screen_w_ = width;
    screen_h_ = height;
}

void GlRenderer::upload(const FrameView& frame) {
    const bool rgba = frame.format == PixelFormat::XRGB8888;
    const GLenum format = rgba ? GL_RGBA : GL_RGB;
    const GLenum type = rgba ? GL_UNSIGNED_BYTE : GL_UNSIGNED_SHORT_5_6_5;
    glBindTexture(GL_TEXTURE_2D, texture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, rgba ? 4 : 2);  // rows are tightly packed
    const auto w = static_cast<GLsizei>(frame.width);
    const auto h = static_cast<GLsizei>(frame.height);
    if (frame.width != tex_w_ || frame.height != tex_h_ || frame.format != tex_format_) {
        glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(format), w, h, 0, format, type, frame.data);
        tex_w_ = frame.width;
        tex_h_ = frame.height;
        tex_format_ = frame.format;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, format, type, frame.data);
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
    glBindTexture(GL_TEXTURE_2D, texture_);
    glUniform1i(p.tex, 0);
    glUniform1f(p.swap, tex_format_ == PixelFormat::XRGB8888 ? 1.0f : 0.0f);
    glUniform2f(p.tex_size, static_cast<float>(tex_w_), static_cast<float>(tex_h_));
    glUniform2f(p.out_size, static_cast<float>(vp.width), static_cast<float>(vp.height));
    glUniform2f(p.uv_max, 1.0f, 1.0f);
    glBindBuffer(GL_ARRAY_BUFFER, quad_);
    glEnableVertexAttribArray(static_cast<GLuint>(p.pos));
    glVertexAttribPointer(static_cast<GLuint>(p.pos), 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

}  // namespace khel::android
