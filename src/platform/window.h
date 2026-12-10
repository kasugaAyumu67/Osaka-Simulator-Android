#pragma once

// Portable SDL2 + OpenGL 3.3 Core window wrapper replacing MFC App_MainWnd (VA 0x00427260).
// Supports Window&Clip (SDL_CreateShapedWindow + graceful fallback), Window, Fullscreen,
// TopmostMode, FixMode, InitX/InitY bounds clamping (VA 0x00427430), and native WM dragging
// via SDL_SetWindowHitTest.

#include "platform/clipper.h"
#include "platform/config.h"
#include "platform/input.h"

#include <SDL.h>

#include <cstdint>
#include <string>
#include <vector>

namespace osaka::platform {

// Matches App_MainWnd_CalcRectAndStyle (VA 0x00427430): keeps at least 8 pixels on screen.
void clamp_initial_window_pos(int32_t& x,
                              int32_t& y,
                              int32_t width,
                              int32_t height,
                              int32_t screen_w,
                              int32_t screen_h,
                              bool fullscreen);

// Returns descending MSAA sample fallback chain ending in 0 (e.g. 4 -> {4, 2, 0}).
std::vector<int> build_msaa_fallback_chain(int requested_samples);

enum class WindowDragMode : uint8_t {
    None = 0,          // Disable client-area dragging
    FullWindow = 1,    // Entire client area draggable (unless FixMode or Fullscreen)
    ClipperBorder = 2, // Only outer ring outside inner circle draggable (VA 0x00459BF0)
};

enum class WindowHitTestResult : uint8_t {
    Normal = 0,    // Click is delivered to the application (SDL mouse events)
    Draggable = 1, // Click is consumed by the window manager to move the window
};

// Snapshot of every flag that drives SDL_SetWindowHitTest, kept as plain data so the
// decision can be unit-tested without an SDL window.
struct WindowHitTestState {
    WindowDragMode drag_mode = WindowDragMode::FullWindow;
    bool fullscreen = false;
    bool fix_mode = false;
    bool clipper_active = false;
    // True while a modal UI overlay (CONFIGMENU, TSU_HANTV, Ending) needs every left click.
    bool ui_modal_active = false;
};

// Pure hit-test decision used by the SDL callback (App_System_HitTestCursor VA 0x00459BF0).
// ClipperBorder only drags inside the outer ring of an active shaped Clipper window; in the
// standard bordered Window mode the title bar handles dragging, so the client area stays
// Normal and left clicks reach CONFIGMENU / TSU_HANTV / Manual Camera.
WindowHitTestResult resolve_window_hit_test(const WindowHitTestState& state,
                                            int32_t x,
                                            int32_t y,
                                            int32_t window_w,
                                            int32_t window_h);

// Maps SDL mouse coordinates (window points) to drawable pixels used by glViewport and UI
// picking. They differ on HiDPI displays / scaled compositors.
void map_window_point_to_drawable(float win_x,
                                  float win_y,
                                  int window_w,
                                  int window_h,
                                  int drawable_w,
                                  int drawable_h,
                                  float& out_x,
                                  float& out_y);

class PlatformWindow {
public:
    PlatformWindow() = default;
    ~PlatformWindow();

    PlatformWindow(const PlatformWindow&) = delete;
    PlatformWindow& operator=(const PlatformWindow&) = delete;

    // Creates the SDL2 window and OpenGL 3.3 Core context using AppConfig.
    // If cfg.is_clipper_mode() and optional clipper_mask is non-null, attempts a shaped
    // transparent window with automatic graceful fallback to a standard window.
    bool create(const AppConfig& cfg,
                const char* title,
                const ClipperMask* clipper_mask = nullptr,
                std::string* error_out = nullptr);

    // Updates window preset/mode/clipper mask at runtime.
    // Cleanly recreates the SDL window/GL context when resizing or toggling shaped Clipper
    // windows on X11/Windows so the shape mask and fullscreen transitions stay valid.
    bool reconfigure(const AppConfig& new_cfg,
                     const ClipperMask* clipper_mask = nullptr,
                     std::string* error_out = nullptr);

    void destroy();

    // Pumps all pending SDL events into InputState.
    void poll_events(InputState& input);

    void swap_buffers();

    void drawable_size(int& out_w, int& out_h) const;
    void window_size(int& out_w, int& out_h) const;
    void window_position(int& out_x, int& out_y) const;
    void set_position(int x, int y);
    void move_by(int dx, int dy);

    // Toggles fullscreen. When transitioning to/from a shaped Clipper window, cleanly
    // removes the shape for fullscreen and restores the cached Clipper mask on exit.
    bool set_fullscreen(bool fullscreen, std::string* error_out = nullptr);
    bool set_topmost(bool topmost);
    void set_fix_mode(bool fixed);
    void set_drag_mode(WindowDragMode mode);
    // While true, the client area never acts as a drag handle (modal UI owns the mouse).
    void set_ui_modal_active(bool active) { ui_modal_active_ = active; }
    bool ui_modal_active() const { return ui_modal_active_; }
    WindowHitTestState hit_test_state() const;
    void set_msaa_samples(int samples);
    void set_window_size(int width, int height);
    void set_title(const char* title);

    SDL_Window* sdl_window() const { return window_; }
    SDL_GLContext gl_context() const { return gl_ctx_; }
    uint64_t gl_context_generation() const { return gl_context_gen_; }
    int msaa_samples() const { return actual_msaa_samples_; }
    bool is_open() const { return window_ != nullptr; }
    bool clipper_active() const { return clipper_active_; }
    bool is_fullscreen() const { return fullscreen_; }
    bool is_position_fixed() const { return fix_mode_; }
    WindowDragMode drag_mode() const { return drag_mode_; }

private:
    bool create_internal(const AppConfig& cfg,
                         const ClipperMask* clipper_mask,
                         bool use_saved_pos,
                         std::string* error_out);
    void destroy_window_only();
    bool apply_clipper_shape(const ClipperMask& mask);
    void install_hit_test();

    static SDL_HitTestResult SDLCALL sdl_hit_test_callback(SDL_Window* win,
                                                           const SDL_Point* area,
                                                           void* data);

    SDL_Window* window_ = nullptr;
    SDL_GLContext gl_ctx_ = nullptr;
    uint64_t gl_context_gen_ = 0;
    int requested_msaa_samples_ = 4;
    int actual_msaa_samples_ = 0;
    bool sdl_video_owned_ = false;
    bool clipper_active_ = false;
    bool fullscreen_ = false;
    bool fix_mode_ = false;
    WindowDragMode drag_mode_ = WindowDragMode::FullWindow;
    bool ui_modal_active_ = false;

    std::string title_;
    AppConfig current_cfg_{};
    int32_t saved_window_mode_ = 1; // Pre-fullscreen mode to restore on set_fullscreen(false)
    int32_t saved_pos_x_ = 0;
    int32_t saved_pos_y_ = 0;
    bool has_saved_pos_ = false;
    ClipperMask cached_clipper_mask_{};
    bool has_cached_mask_ = false;
};

} // namespace osaka::platform
