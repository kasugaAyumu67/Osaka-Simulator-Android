#include "platform/window.h"

#include <SDL_shape.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace osaka::platform {

void clamp_initial_window_pos(int32_t& x,
                              int32_t& y,
                              int32_t width,
                              int32_t height,
                              int32_t screen_w,
                              int32_t screen_h,
                              bool fullscreen) {
    // Matches App_MainWnd_CalcRectAndStyle (VA 0x00427430).
    if (fullscreen || x < 8 - width || x > screen_w - 8) {
        x = 0;
    }
    if (fullscreen || y < 8 - height || y > screen_h - 8) {
        y = 0;
    }
}

std::vector<int> build_msaa_fallback_chain(int requested_samples) {
    std::vector<int> chain;
    const int req = std::clamp(requested_samples, 0, 16);
    auto push_unique = [&](int v) {
        if (std::find(chain.begin(), chain.end(), v) == chain.end()) {
            chain.push_back(v);
        }
    };
    if (req > 0) {
        push_unique(req);
        if (req > 4) push_unique(4);
        if (req > 2) push_unique(2);
    }
    push_unique(0);
    return chain;
}

WindowHitTestResult resolve_window_hit_test(const WindowHitTestState& state,
                                            int32_t x,
                                            int32_t y,
                                            int32_t window_w,
                                            int32_t window_h) {
    if (state.fullscreen || state.fix_mode || state.ui_modal_active ||
        state.drag_mode == WindowDragMode::None) {
        return WindowHitTestResult::Normal;
    }
    if (state.drag_mode == WindowDragMode::ClipperBorder) {
        // Bordered Window mode (or Clipper fallback without a shape) keeps the WM title bar
        // for dragging: making the whole client area draggable would swallow every left
        // click before SDL can deliver it to CONFIGMENU / TSU_HANTV / Manual Camera.
        if (!state.clipper_active) {
            return WindowHitTestResult::Normal;
        }
        return clipper_is_drag_border(x, y, window_w, window_h) ? WindowHitTestResult::Draggable
                                                                : WindowHitTestResult::Normal;
    }
    return WindowHitTestResult::Draggable;
}

void map_window_point_to_drawable(float win_x,
                                  float win_y,
                                  int window_w,
                                  int window_h,
                                  int drawable_w,
                                  int drawable_h,
                                  float& out_x,
                                  float& out_y) {
    if (window_w <= 0 || window_h <= 0 || drawable_w <= 0 || drawable_h <= 0) {
        out_x = win_x;
        out_y = win_y;
        return;
    }
    out_x = win_x * static_cast<float>(drawable_w) / static_cast<float>(window_w);
    out_y = win_y * static_cast<float>(drawable_h) / static_cast<float>(window_h);
}

PlatformWindow::~PlatformWindow() {
    destroy();
}

bool PlatformWindow::create(const AppConfig& cfg,
                            const char* title,
                            const ClipperMask* clipper_mask,
                            std::string* error_out) {
    destroy();

    if ((SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0u) {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            if (error_out) {
                *error_out = std::string("SDL_Init(VIDEO) failed: ") + SDL_GetError();
            }
            return false;
        }
        sdl_video_owned_ = true;
    }

    title_ = (title != nullptr) ? title : "Osaka Simulator";
    saved_window_mode_ = cfg.is_fullscreen()
                             ? static_cast<int32_t>(WindowMode::Window)
                             : cfg.window_mode;
    has_saved_pos_ = false;
    has_cached_mask_ = false;
    cached_clipper_mask_ = ClipperMask{};

    if (!create_internal(cfg, clipper_mask, false, error_out)) {
        destroy();
        return false;
    }
    return true;
}

bool PlatformWindow::reconfigure(const AppConfig& new_cfg,
                                 const ClipperMask* clipper_mask,
                                 std::string* error_out) {
    if (window_ == nullptr) {
        return create(new_cfg, title_.c_str(), clipper_mask, error_out);
    }

    if (!fullscreen_) {
        int cur_x = 0;
        int cur_y = 0;
        SDL_GetWindowPosition(window_, &cur_x, &cur_y);
        saved_pos_x_ = cur_x;
        saved_pos_y_ = cur_y;
        has_saved_pos_ = true;
    }

    if (!new_cfg.is_fullscreen()) {
        saved_window_mode_ = new_cfg.window_mode;
    }

    const ClipperMask* effective_mask = clipper_mask;
    if (effective_mask == nullptr && new_cfg.is_clipper_mode() && has_cached_mask_ &&
        cached_clipper_mask_.width == static_cast<uint32_t>(new_cfg.window_width()) &&
        cached_clipper_mask_.height == static_cast<uint32_t>(new_cfg.window_height())) {
        effective_mask = &cached_clipper_mask_;
    }

    const bool want_shaped =
        new_cfg.is_clipper_mode() && !new_cfg.is_fullscreen() &&
        effective_mask != nullptr && !effective_mask->alpha.empty();

    // Fast path: non-shaped -> non-shaped without changing fullscreen state.
    if (!clipper_active_ && !want_shaped && (fullscreen_ == new_cfg.is_fullscreen())) {
        current_cfg_ = new_cfg;
        fix_mode_ = new_cfg.is_position_fixed();
        if (!fullscreen_) {
            SDL_SetWindowSize(window_, new_cfg.window_width(), new_cfg.window_height());
        }
        SDL_SetWindowAlwaysOnTop(window_, new_cfg.is_topmost() ? SDL_TRUE : SDL_FALSE);
        install_hit_test();
        return true;
    }

    // Shaped windows on X11/Windows have fixed-size XShape/HRGN masks and borderless
    // geometry, so resizing a Clipper window or toggling between shaped and fullscreen
    // cleanly recreates the SDL window and OpenGL context.
    return create_internal(new_cfg, effective_mask, true, error_out);
}

bool PlatformWindow::create_internal(const AppConfig& cfg,
                                     const ClipperMask* clipper_mask,
                                     bool use_saved_pos,
                                     std::string* error_out) {
    destroy_window_only();

    SDL_Rect display_bounds{0, 0, 1280, 1024};
    if (SDL_GetDisplayBounds(0, &display_bounds) != 0) {
        display_bounds = {0, 0, 1280, 1024};
    }

    const int32_t width = cfg.window_width();
    const int32_t height = cfg.window_height();
    int32_t pos_x = (use_saved_pos && has_saved_pos_) ? saved_pos_x_ : cfg.init_x;
    int32_t pos_y = (use_saved_pos && has_saved_pos_) ? saved_pos_y_ : cfg.init_y;
    clamp_initial_window_pos(pos_x,
                             pos_y,
                             width,
                             height,
                             display_bounds.w,
                             display_bounds.h,
                             cfg.is_fullscreen());

    current_cfg_ = cfg;
    fullscreen_ = cfg.is_fullscreen();
    fix_mode_ = cfg.is_position_fixed();
    clipper_active_ = false;
    actual_msaa_samples_ = 0;

    if (clipper_mask != nullptr && !clipper_mask->alpha.empty()) {
        cached_clipper_mask_ = *clipper_mask;
        has_cached_mask_ = true;
    }

    // Create hidden first so XShape mask, GL context, and target position are applied
    // before X11/WM maps the window (avoids top-left teleport flash during reconfigure).
    Uint32 base_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN;
    if (cfg.is_topmost()) {
        base_flags |= SDL_WINDOW_ALWAYS_ON_TOP;
    }
    if (cfg.is_fullscreen()) {
        base_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    }

    // Attempt MSAA 4x -> 2x -> 0x gracefully so drivers/compositors without MSAA still boot.
    const auto msaa_chain = build_msaa_fallback_chain(requested_msaa_samples_);
    std::string last_err;
    for (int samples : msaa_chain) {
        destroy_window_only();
        fullscreen_ = cfg.is_fullscreen();
        clipper_active_ = false;

        SDL_GL_ResetAttributes();
#if defined(__ANDROID__)
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
#else
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#endif
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples > 0 ? 1 : 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples);

        // Attempt shaped window for Window&Clip mode (VA 0x00427920), with graceful fallback.
        if (cfg.is_clipper_mode() && !cfg.is_fullscreen() &&
            clipper_mask != nullptr && !clipper_mask->alpha.empty()) {
            const Uint32 shaped_flags = base_flags | SDL_WINDOW_BORDERLESS;
            SDL_Window* shaped =
                SDL_CreateShapedWindow(title_.c_str(),
                                       static_cast<unsigned int>(std::max(0, pos_x)),
                                       static_cast<unsigned int>(std::max(0, pos_y)),
                                       static_cast<unsigned int>(width),
                                       static_cast<unsigned int>(height),
                                       shaped_flags);
            if (shaped != nullptr && SDL_IsShapedWindow(shaped) == SDL_TRUE) {
                window_ = shaped;
                if (apply_clipper_shape(*clipper_mask)) {
                    clipper_active_ = true;
                } else {
                    SDL_DestroyWindow(window_);
                    window_ = nullptr;
                }
            } else if (shaped != nullptr) {
                SDL_DestroyWindow(shaped);
            }
        }

        if (window_ == nullptr) {
            Uint32 flags = base_flags;
            if (!cfg.is_fullscreen()) {
                flags |= SDL_WINDOW_RESIZABLE;
            }
            const int create_x = cfg.is_fullscreen() ? SDL_WINDOWPOS_UNDEFINED : pos_x;
            const int create_y = cfg.is_fullscreen() ? SDL_WINDOWPOS_UNDEFINED : pos_y;
            window_ = SDL_CreateWindow(title_.c_str(), create_x, create_y, width, height, flags);
            if (window_ == nullptr) {
                last_err = std::string("SDL_CreateWindow failed: ") + SDL_GetError();
                continue;
            }
        }

        if (!cfg.is_fullscreen()) {
            SDL_SetWindowPosition(window_, pos_x, pos_y);
        }

        gl_ctx_ = SDL_GL_CreateContext(window_);
        if (gl_ctx_ == nullptr) {
            last_err = std::string("SDL_GL_CreateContext failed: ") + SDL_GetError();
            destroy_window_only();
            continue;
        }

        int got_samples = 0;
        SDL_GL_GetAttribute(SDL_GL_MULTISAMPLESAMPLES, &got_samples);
        actual_msaa_samples_ = std::max(0, got_samples);
        ++gl_context_gen_;
        SDL_GL_SetSwapInterval(1);
        install_hit_test();
        SDL_ShowWindow(window_);
        return true;
    }

    if (error_out) {
        *error_out = last_err.empty() ? "Failed to create SDL2/OpenGL window" : last_err;
    }
    destroy_window_only();
    return false;
}

void PlatformWindow::destroy_window_only() {
    if (gl_ctx_ != nullptr) {
        SDL_GL_DeleteContext(gl_ctx_);
        gl_ctx_ = nullptr;
    }
    if (window_ != nullptr) {
        SDL_SetWindowHitTest(window_, nullptr, nullptr);
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    clipper_active_ = false;
    fullscreen_ = false;
}

void PlatformWindow::install_hit_test() {
    if (window_ == nullptr) {
        return;
    }
    if (!fullscreen_ && !fix_mode_ && drag_mode_ != WindowDragMode::None) {
        SDL_SetWindowHitTest(window_, &PlatformWindow::sdl_hit_test_callback, this);
    } else {
        SDL_SetWindowHitTest(window_, nullptr, nullptr);
    }
}

SDL_HitTestResult SDLCALL PlatformWindow::sdl_hit_test_callback(SDL_Window* win,
                                                                const SDL_Point* area,
                                                                void* data) {
    const auto* self = static_cast<const PlatformWindow*>(data);
    if (self == nullptr || area == nullptr) {
        return SDL_HITTEST_NORMAL;
    }
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(win, &w, &h);
    return resolve_window_hit_test(self->hit_test_state(), area->x, area->y, w, h) ==
                   WindowHitTestResult::Draggable
               ? SDL_HITTEST_DRAGGABLE
               : SDL_HITTEST_NORMAL;
}

WindowHitTestState PlatformWindow::hit_test_state() const {
    WindowHitTestState s;
    s.drag_mode = drag_mode_;
    s.fullscreen = fullscreen_;
    s.fix_mode = fix_mode_;
    s.clipper_active = clipper_active_;
    s.ui_modal_active = ui_modal_active_;
    return s;
}

bool PlatformWindow::apply_clipper_shape(const ClipperMask& mask) {
    if (window_ == nullptr || mask.width == 0u || mask.height == 0u) {
        return false;
    }

    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0,
                                                       static_cast<int>(mask.width),
                                                       static_cast<int>(mask.height),
                                                       32,
                                                       SDL_PIXELFORMAT_RGBA32);
    if (surf == nullptr) {
        return false;
    }

    if (SDL_LockSurface(surf) == 0) {
        for (uint32_t y = 0; y < mask.height; ++y) {
            uint8_t* dst = static_cast<uint8_t*>(surf->pixels) +
                           static_cast<size_t>(y) * static_cast<size_t>(surf->pitch);
            const uint8_t* src = mask.alpha.data() + static_cast<size_t>(y) * mask.width;
            for (uint32_t x = 0; x < mask.width; ++x) {
                dst[x * 4u + 0u] = 255u;
                dst[x * 4u + 1u] = 255u;
                dst[x * 4u + 2u] = 255u;
                dst[x * 4u + 3u] = src[x];
            }
        }
        SDL_UnlockSurface(surf);
    }

    SDL_WindowShapeMode mode{};
    mode.mode = ShapeModeBinarizeAlpha;
    mode.parameters.binarizationCutoff = 128;

    const int rc = SDL_SetWindowShape(window_, surf, &mode);
    SDL_FreeSurface(surf);
    return (rc == 0);
}

void PlatformWindow::destroy() {
    destroy_window_only();
    if (sdl_video_owned_) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        sdl_video_owned_ = false;
    }
    has_saved_pos_ = false;
    has_cached_mask_ = false;
    cached_clipper_mask_ = ClipperMask{};
}

void PlatformWindow::poll_events(InputState& input) {
    input.begin_frame();
    SDL_Event ev{};
    while (SDL_PollEvent(&ev) != 0) {
        input.handle_event(ev);
    }
}

void PlatformWindow::swap_buffers() {
    if (window_ != nullptr) {
        SDL_GL_SwapWindow(window_);
    }
}

void PlatformWindow::drawable_size(int& out_w, int& out_h) const {
    out_w = 1;
    out_h = 1;
    if (window_ != nullptr) {
        SDL_GL_GetDrawableSize(window_, &out_w, &out_h);
        if (out_w <= 0) {
            out_w = 1;
        }
        if (out_h <= 0) {
            out_h = 1;
        }
    }
}

void PlatformWindow::window_size(int& out_w, int& out_h) const {
    out_w = 1;
    out_h = 1;
    if (window_ != nullptr) {
        SDL_GetWindowSize(window_, &out_w, &out_h);
        out_w = std::max(1, out_w);
        out_h = std::max(1, out_h);
    }
}

void PlatformWindow::window_position(int& out_x, int& out_y) const {
    out_x = 0;
    out_y = 0;
    if (window_ != nullptr) {
        SDL_GetWindowPosition(window_, &out_x, &out_y);
    }
}

void PlatformWindow::set_position(int x, int y) {
    if (window_ != nullptr && !fullscreen_ && !fix_mode_) {
        SDL_SetWindowPosition(window_, x, y);
    }
}

void PlatformWindow::move_by(int dx, int dy) {
    if (window_ == nullptr || fullscreen_ || fix_mode_ || (dx == 0 && dy == 0)) {
        return;
    }
    int x = 0;
    int y = 0;
    SDL_GetWindowPosition(window_, &x, &y);
    SDL_SetWindowPosition(window_, x + dx, y + dy);
}

bool PlatformWindow::set_fullscreen(bool fullscreen, std::string* error_out) {
    if (window_ == nullptr) {
        return false;
    }
    if (fullscreen == fullscreen_) {
        return true;
    }

    const bool restore_clipper =
        (!fullscreen && saved_window_mode_ == static_cast<int32_t>(WindowMode::WindowClip));

    // On X11/Cinnamon, toggling fullscreen directly on an SDL_CreateShapedWindow fails or
    // snaps back to the corner. Recreate as a standard fullscreen window and restore the
    // shaped Clipper window when leaving fullscreen.
    if (clipper_active_ || restore_clipper) {
        AppConfig next_cfg = current_cfg_;
        next_cfg.window_mode =
            fullscreen ? static_cast<int32_t>(WindowMode::Fullscreen) : saved_window_mode_;
        const ClipperMask* mask_ptr =
            (restore_clipper && has_cached_mask_) ? &cached_clipper_mask_ : nullptr;
        return reconfigure(next_cfg, mask_ptr, error_out);
    }

    if (fullscreen) {
        int cur_x = 0;
        int cur_y = 0;
        SDL_GetWindowPosition(window_, &cur_x, &cur_y);
        saved_pos_x_ = cur_x;
        saved_pos_y_ = cur_y;
        has_saved_pos_ = true;
    }

    const Uint32 flag = fullscreen ? static_cast<Uint32>(SDL_WINDOW_FULLSCREEN_DESKTOP) : 0u;
    if (SDL_SetWindowFullscreen(window_, flag) != 0) {
        if (error_out) {
            *error_out = std::string("SDL_SetWindowFullscreen failed: ") + SDL_GetError();
        }
        return false;
    }
    fullscreen_ = fullscreen;
    current_cfg_.window_mode =
        fullscreen ? static_cast<int32_t>(WindowMode::Fullscreen) : saved_window_mode_;
    install_hit_test();
    return true;
}

bool PlatformWindow::set_topmost(bool topmost) {
    if (window_ == nullptr) {
        return false;
    }
    current_cfg_.topmost_mode = topmost ? 1 : 0;
    SDL_SetWindowAlwaysOnTop(window_, topmost ? SDL_TRUE : SDL_FALSE);
    return true;
}

void PlatformWindow::set_fix_mode(bool fixed) {
    fix_mode_ = fixed;
    current_cfg_.fix_mode = fixed ? 1 : 0;
    install_hit_test();
}

void PlatformWindow::set_drag_mode(WindowDragMode mode) {
    drag_mode_ = mode;
    install_hit_test();
}

void PlatformWindow::set_msaa_samples(int samples) {
    requested_msaa_samples_ = std::clamp(samples, 0, 16);
}

void PlatformWindow::set_window_size(int width, int height) {
    if (window_ != nullptr && !fullscreen_ && width > 0 && height > 0) {
        SDL_SetWindowSize(window_, width, height);
    }
}

void PlatformWindow::set_title(const char* title) {
    if (title != nullptr) {
        title_ = title;
        if (window_ != nullptr) {
            SDL_SetWindowTitle(window_, title_.c_str());
        }
    }
}

} // namespace osaka::platform
