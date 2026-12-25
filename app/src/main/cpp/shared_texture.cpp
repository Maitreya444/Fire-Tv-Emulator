#include "shared_texture.h"

#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <android/hardware_buffer.h>

#include <cstdint>
#include <cstring>

namespace khel::android {
namespace {

constexpr std::size_t bytes_per_pixel(PixelFormat format) { return format == PixelFormat::XRGB8888 ? 4 : 2; }

}  // namespace

bool SharedTexture::attach_to_bound_texture(unsigned width, unsigned height, PixelFormat format) {
    release();
    if (__builtin_available(android 26, *)) {
        // Newer than the oldest Android this app supports, so looked up here.
        const auto get_client_buffer = reinterpret_cast<PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC>(
            eglGetProcAddress("eglGetNativeClientBufferANDROID"));
        const auto create_image = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
        const auto image_to_texture = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(
            eglGetProcAddress("glEGLImageTargetTexture2DOES"));
        if (!get_client_buffer || !create_image || !image_to_texture) return false;

        AHardwareBuffer_Desc desc{};
        desc.width = width;
        desc.height = height;
        desc.layers = 1;
        // XRGB8888 has its bytes in the order B, G, R, unused; the shader swaps them.
        desc.format = format == PixelFormat::XRGB8888 ? AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM
                                                      : AHARDWAREBUFFER_FORMAT_R5G6B5_UNORM;
        desc.usage = AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
        if (AHardwareBuffer_allocate(&desc, &buffer_) != 0) {
            buffer_ = nullptr;
            return false;
        }
        AHardwareBuffer_describe(buffer_, &desc);  // fills in the stride
        stride_bytes_ = desc.stride * bytes_per_pixel(format);

        display_ = eglGetCurrentDisplay();
        image_ = create_image(display_, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, get_client_buffer(buffer_), nullptr);
        if (image_ == EGL_NO_IMAGE_KHR) {
            release();
            return false;
        }
        while (glGetError() != GL_NO_ERROR) {}
        image_to_texture(GL_TEXTURE_2D, image_);
        if (glGetError() == GL_NO_ERROR) return true;
        release();
    }
    return false;
}

bool SharedTexture::write(const FrameView& frame) {
    if (__builtin_available(android 26, *)) {
        void* pixels = nullptr;
        if (!buffer_ || AHardwareBuffer_lock(buffer_, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, -1, nullptr, &pixels) != 0) {
            return false;
        }
        const std::size_t row_bytes = frame.width * bytes_per_pixel(frame.format);
        auto* to = static_cast<std::uint8_t*>(pixels);
        for (unsigned y = 0; y < frame.height; ++y) {
            std::memcpy(to + y * stride_bytes_, frame.data + y * frame.pitch, row_bytes);
        }
        AHardwareBuffer_unlock(buffer_, nullptr);
        return true;
    }
    return false;
}

void SharedTexture::release() {
    if (image_ != EGL_NO_IMAGE_KHR) {
        const auto destroy_image =
            reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
        if (destroy_image) destroy_image(display_, image_);
        image_ = EGL_NO_IMAGE_KHR;
    }
    if (__builtin_available(android 26, *)) {
        if (buffer_) AHardwareBuffer_release(buffer_);
    }
    buffer_ = nullptr;
}

}  // namespace khel::android
