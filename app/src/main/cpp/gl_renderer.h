// gl_renderer.h — draws the game picture with OpenGL ES 2.0.
//
// One texture holds the latest frame; one rectangle shows it in the viewport
// chosen by the screen size setting. Two shaders:
//   crisp:  "sharp bilinear" — pixels stay sharp but evenly sized when stretched
//   smooth: plain bilinear filtering
//
// All methods run on the GL thread.
#pragma once

#include "khel/emulator.h"
#include "khel/viewport.h"

#include <GLES2/gl2.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace khel::android {

class GlRenderer {
public:
    // Call from onSurfaceCreated. The EGL context may be new, so every GL
    // object is created again; the old ones died with the old context.
    bool init();
    void resize(int width, int height);
    void set_crisp(bool crisp) noexcept { crisp_ = crisp; }

    // Uploads the frame if it changed, then draws it into `viewport`.
    void draw(const FrameView& frame, const Rect& viewport);

    int width() const noexcept { return screen_w_; }
    int height() const noexcept { return screen_h_; }

private:
    struct Program {
        GLuint id = 0;
        GLint pos = -1, tex = -1, swap = -1, tex_size = -1, texel = -1, scale = -1, uv_max = -1;
    };
    static Program build(const char* fragment);
    void upload(const FrameView& frame);

    Program crisp_program_, smooth_program_;
    // The GPU may still be reading the last picture. Writing the next one into
    // another texture means the driver never has to wait for it.
    static constexpr std::size_t kTextures = 3;
    std::array<GLuint, kTextures> textures_{};
    std::size_t current_ = 0;
    GLuint quad_ = 0;
    unsigned tex_w_ = 0, tex_h_ = 0;  // same for all textures
    PixelFormat tex_format_ = PixelFormat::RGB565;
    std::uint64_t uploaded_serial_ = 0;
    bool has_texture_data_ = false;
    bool crisp_ = true;
    int screen_w_ = 0, screen_h_ = 0;
};

}  // namespace khel::android
