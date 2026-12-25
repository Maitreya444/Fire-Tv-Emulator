// shared_texture.h — a picture in memory that the CPU and the GPU share.
//
// With glTexSubImage2D the driver copies every picture into the GPU's own
// layout while the game thread waits. An Android hardware buffer (Android 8 and
// newer) needs no such copy: the CPU writes the pixels, the GPU draws from them.
//
// The caller must not write while the GPU may still be drawing from the buffer:
// use several in turn. GL thread only.
#pragma once

#include "khel/emulator.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

struct AHardwareBuffer;

namespace khel::android {

class SharedTexture {
public:
    SharedTexture() = default;
    ~SharedTexture() { release(); }
    SharedTexture(const SharedTexture&) = delete;
    SharedTexture& operator=(const SharedTexture&) = delete;

    // Gives the bound GL_TEXTURE_2D a new shared buffer of this size. False if
    // this device can't: the texture is then unchanged.
    bool attach_to_bound_texture(unsigned width, unsigned height, PixelFormat format);

    bool write(const FrameView& frame);
    void release();

private:
    AHardwareBuffer* buffer_ = nullptr;
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLImageKHR image_ = EGL_NO_IMAGE_KHR;
    std::size_t stride_bytes_ = 0;  // from one row to the next in the buffer
};

}  // namespace khel::android
