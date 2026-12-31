#include "render/screenshot.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <ios>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <glad/gl.h>
#include <stb_image_write.h>

#include "render/gl_handle.hpp"
#include "render/viewport.hpp"
#include "util/utf8_path.hpp"

namespace manifold {

namespace {

/// The bytes that stb_image_write made, see encode_png().
struct EncodedImage {
    std::string bytes;
    std::exception_ptr error;  ///< What went wrong while `bytes` were stored, if anything.
};

/// Encodes an image as a PNG file in memory. The game writes the file, not stb_image_write, whose fopen() can't open
/// paths with characters outside the system's code page on Windows.
///
/// \param pixels   The rows of the image, without gaps.
/// \param channels Bytes per pixel.
/// \return The bytes of the file, or none if the image can't be encoded.
std::string encode_png(std::span<const std::uint8_t> pixels, int width, int height, int channels) {
    // An exception must not leave the callback: stb_image_write would not free its memory. It is thrown again once
    // stb_image_write has returned.
    const auto store = [](void* context, void* data, int size) {
        auto& image = *static_cast<EncodedImage*>(context);
        try {
            image.bytes.append(static_cast<const char*>(data), static_cast<std::size_t>(size));
        } catch (...) {
            image.error = std::current_exception();
        }
    };
    EncodedImage image;
    const int encoded = stbi_write_png_to_func(store, &image, width, height, channels, pixels.data(), width * channels);
    if (image.error) {
        std::rethrow_exception(image.error);
    }
    return encoded != 0 ? std::move(image.bytes) : std::string();
}

}  // namespace

void save_screenshot(const std::string& path, int width, int height) {
    constexpr int kChannels = 3;
    const auto row_size = static_cast<std::size_t>(width) * kChannels;
    std::vector<std::uint8_t> pixels(row_size * static_cast<std::size_t>(height));
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

    // OpenGL rows go bottom to top, PNG rows top to bottom.
    stbi_flip_vertically_on_write(1);
    const std::string png = encode_png(pixels, width, height, kChannels);
    if (png.empty()) {
        throw std::runtime_error("failed to encode screenshot: " + path);
    }
    std::ofstream file(utf8_to_path(path), std::ios::binary | std::ios::trunc);
    file << png;
    file.close();
    if (!file) {
        throw std::runtime_error("failed to write screenshot: " + path);
    }
}

OffscreenFramebuffer::OffscreenFramebuffer(const PixelSize& size) {
    GLint max_size = 0;
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &max_size);
    if (size.width < 1 || size.height < 1 || size.width > max_size || size.height > max_size) {
        throw std::runtime_error("off-screen framebuffer size must be from 1 to " + std::to_string(max_size) +
                                 ", not " + std::to_string(size.width) + " x " + std::to_string(size.height));
    }
    color_ = GlRenderbuffer::create();
    glBindRenderbuffer(GL_RENDERBUFFER, color_.id());
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGB8, size.width, size.height);
    depth_ = GlRenderbuffer::create();
    glBindRenderbuffer(GL_RENDERBUFFER, depth_.id());
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, size.width, size.height);
    framebuffer_ = GlFramebuffer::create();
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color_.id());
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_.id());
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        throw std::runtime_error("off-screen framebuffer is incomplete: status " + std::to_string(status));
    }
}

// Also when another framebuffer is bound by now, e.g. because drawing failed.
OffscreenFramebuffer::~OffscreenFramebuffer() { glBindFramebuffer(GL_FRAMEBUFFER, 0); }

}  // namespace manifold
