#include "platform/window.hpp"

#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_video.h>
#include <glad/gl.h>

#include "render/viewport.hpp"
#include "util/log.hpp"

namespace manifold {

namespace {

/// Combines `what` with SDL's last error message.
std::string sdl_error(const std::string& what) { return what + ": " + SDL_GetError(); }

/// A string from glGetString, or "unknown" if OpenGL doesn't give one.
std::string gl_string(GLenum name) {
    const GLubyte* text = glGetString(name);
    if (text == nullptr) {
        return "unknown";
    }
    std::string result;
    for (; *text != 0; ++text) {
        result += static_cast<char>(*text);
    }
    return result;
}

// Of OpenGL 4.5 and of the extensions GL_KHR_robustness and GL_ARB_robustness, which the headers of OpenGL 4.1 lack.
constexpr GLenum kResetNotificationStrategy = 0x8256;  // GL_RESET_NOTIFICATION_STRATEGY
constexpr GLint kLoseContextOnReset = 0x8252;          // GL_LOSE_CONTEXT_ON_RESET

/// glGetGraphicsResetStatus(), which gives GL_NO_ERROR until the driver was reset.
using ResetStatusFunction = GLenum(GLAD_API_PTR*)();

/// Whether the context has the extension `name`.
bool has_gl_extension(std::string_view name) {
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const GLubyte* extension = glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i));
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): OpenGL gives text as unsigned bytes.
        if (extension != nullptr && name == reinterpret_cast<const char*>(extension)) {
            return true;
        }
    }
    return false;
}

/// The function that tells whether the driver was reset, if the current context loses its state on a reset and tells
/// of it, as the window asks, or null.
///
/// \param version The context's version, as gladLoadGL() gives it.
SDL_FunctionPointer find_reset_status(int version) {
    const bool core =
        GLAD_VERSION_MAJOR(version) > 4 || (GLAD_VERSION_MAJOR(version) == 4 && GLAD_VERSION_MINOR(version) >= 5);
    const bool khr = has_gl_extension("GL_KHR_robustness");
    const bool arb = has_gl_extension("GL_ARB_robustness");
    if (!core && !khr && !arb) {
        return nullptr;
    }
    GLint strategy = 0;
    glGetIntegerv(kResetNotificationStrategy, &strategy);
    if (strategy != kLoseContextOnReset) {
        return nullptr;
    }
    SDL_FunctionPointer function = nullptr;
    if (core || khr) {
        function = SDL_GL_GetProcAddress("glGetGraphicsResetStatus");
    }
    if (function == nullptr && arb) {
        function = SDL_GL_GetProcAddress("glGetGraphicsResetStatusARB");
    }
    return function;
}

}  // namespace

Window::Window(const std::string& title, int width, int height, bool fullscreen) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        throw std::runtime_error(sdl_error("SDL_Init failed"));
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, kGlMajorVersion);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, kGlMinorVersion);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    // macOS only gives a core context newer than 3.2 if it is forward compatible. Elsewhere this changes
    // nothing, because the core profile has no deprecated functions anyway.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    // So that a reset of the graphics driver can be noticed, see graphics_reset(). SDL leaves this out where the
    // driver can't do it.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, SDL_GL_CONTEXT_RESET_LOSE_CONTEXT);

    // Without a fullscreen mode set, SDL fills the screen at the desktop's resolution. A full-screen picture is drawn
    // in the screen's pixels, also where the desktop is scaled; the black bars come from fit_viewport().
    const SDL_WindowFlags flags =
        SDL_WINDOW_OPENGL | (fullscreen ? SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY : SDL_WindowFlags{0});
    window_ = SDL_CreateWindow(title.c_str(), width, height, flags);
    if (window_ == nullptr) {
        const std::string error = sdl_error("SDL_CreateWindow failed");
        SDL_Quit();
        throw std::runtime_error(error);
    }
    context_ = SDL_GL_CreateContext(window_);
    if (context_ == nullptr) {
        // In case a driver refuses a context that tells of resets: one without is as good for playing.
        const std::string error = SDL_GetError();
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, SDL_GL_CONTEXT_RESET_NO_NOTIFICATION);
        context_ = SDL_GL_CreateContext(window_);
        if (context_ != nullptr) {
            log_warning("Made the OpenGL context without notifications of driver resets, since with them: {}", error);
        }
    }
    if (context_ == nullptr) {
        const std::string error = sdl_error(
            std::format("SDL_GL_CreateContext failed (OpenGL {}.{} core is needed)", kGlMajorVersion, kGlMinorVersion));
        SDL_DestroyWindow(window_);
        SDL_Quit();
        throw std::runtime_error(error);
    }
    // OpenGL functions can only be loaded once a context exists. Until then, all of them are null.
    // gladLoadGL returns the context's version, or 0 if it can't be read. A context older than requested
    // would load only part of the functions, so it is rejected too.
    const int version = gladLoadGL([](const char* name) -> GLADapiproc { return SDL_GL_GetProcAddress(name); });
    const int major = GLAD_VERSION_MAJOR(version);
    const int minor = GLAD_VERSION_MINOR(version);
    if (version == 0 || major < kGlMajorVersion || (major == kGlMajorVersion && minor < kGlMinorVersion)) {
        SDL_GL_DestroyContext(context_);
        SDL_DestroyWindow(window_);
        SDL_Quit();
        throw std::runtime_error(
            std::format("Loading OpenGL functions failed: got OpenGL {}.{}, but {}.{} core is needed", major, minor,
                        kGlMajorVersion, kGlMinorVersion));
    }
    vsync_ = SDL_GL_SetSwapInterval(1);
    if (!vsync_) {
        log_warning("Turning vsync on failed: {}", SDL_GetError());
    }
    log_info("OpenGL {}, {}, {}", gl_string(GL_VERSION), gl_string(GL_RENDERER), gl_string(GL_VENDOR));
    reset_status_ = find_reset_status(version);
    log_info("OpenGL {} when the graphics driver is reset", reset_status_ != nullptr ? "tells" : "doesn't tell");
    log_info("{}", describe());
}

Window::~Window() {
    SDL_GL_DestroyContext(context_);
    SDL_DestroyWindow(window_);
    SDL_Quit();
}

void Window::set_text_input(bool on) {
    if (on) {
        SDL_StartTextInput(window_);
    } else {
        SDL_StopTextInput(window_);
    }
}

bool Window::text_input() const { return SDL_TextInputActive(window_); }

void Window::set_relative_mouse_mode(bool on) {
    if (!SDL_SetWindowRelativeMouseMode(window_, on)) {
        log_warning("Can't turn relative mouse mode {}: {}", on ? "on" : "off", SDL_GetError());
    }
}

PixelSize Window::size() const {
    PixelSize size;
    SDL_GetWindowSize(window_, &size.width, &size.height);
    return size;
}

PixelSize Window::framebuffer_size() const {
    PixelSize size;
    SDL_GetWindowSizeInPixels(window_, &size.width, &size.height);
    return size;
}

bool Window::graphics_reset() const {
    if (reset_status_ == nullptr) {
        return false;
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): SDL gives OpenGL functions as plain pointers.
    return reinterpret_cast<ResetStatusFunction>(reset_status_)() != GL_NO_ERROR;
}

bool Window::swap_buffers() { return SDL_GL_SwapWindow(window_); }

std::string Window::describe() const {
    const PixelSize units = size();
    const PixelSize pixels = framebuffer_size();
    const bool fullscreen = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    std::string text = std::format("Window: {} x {}, picture of {} x {} pixels, {}", units.width, units.height,
                                   pixels.width, pixels.height, fullscreen ? "full screen" : "windowed");
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window_);
    if (const SDL_DisplayMode* mode = display != 0 ? SDL_GetCurrentDisplayMode(display) : nullptr) {
        text += std::format(", screen {} of {} x {} at {:.0f} Hz, scale {:.2f}", display, mode->w, mode->h,
                            mode->refresh_rate, SDL_GetDisplayContentScale(display));
    }
    const char* driver = SDL_GetCurrentVideoDriver();
    return text + std::format(", video driver {}", driver != nullptr ? driver : "unknown");
}

void Window::set_vsync(bool on) {
    if (on == vsync_) {
        return;
    }
    if (!SDL_GL_SetSwapInterval(on ? 1 : 0)) {
        log_warning("Setting vsync {} failed: {}", on ? "on" : "off", SDL_GetError());
        return;
    }
    vsync_ = on;
}

}  // namespace manifold
