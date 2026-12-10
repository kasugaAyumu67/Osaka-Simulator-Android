#pragma once

// Portable keyboard and mouse state manager replacing DirectInput 8 (Input_InitDirectInput8 VA 0x00467830,
// Input_InitKeyboard VA 0x00466A70, Input_InitMouse VA 0x00466F30, Input_PollAll VA 0x00467CF0,
// DIK->VK mapping table VA 0x004E6184).
//
// Android (touch) mapping, so every PC mouse action has a phone equivalent:
//   one-finger tap ........ left click (SDL touch->mouse emulation)
//   one-finger drag ....... left drag (orbit camera, PC: hold left + move)
//   two-finger pinch ...... mouse wheel (zoom, PC: wheel)
//   long press (~0.45 s) .. right click (cancel dialogs, open/close CONFIGMENU, PC: right click)
//   two-finger tap ........ right click (kept from the first Android build)

#include <SDL_events.h>
#include <SDL_scancode.h>

#include <array>
#include <cstdint>

namespace osaka::platform {

enum class MouseButton : uint8_t {
    Left = 0,
    Right = 1,
    Middle = 2,
    Count = 3,
};

class InputState {
public:
    InputState() = default;

    // Copies current state to previous state and clears per-frame deltas.
    // Call once per frame before pumping SDL events.
    void begin_frame();

    // Processes a single SDL_Event (keyboard, mouse motion/buttons/wheel, touch, quit).
    void handle_event(const SDL_Event& ev);

    // Drawable size in pixels. Touch positions are normalized, so pinch distance needs it.
    void set_surface_size(int32_t w, int32_t h);

    // Keyboard edge/level queries (matching DirectInput 256-byte curr/prev buffers).
    bool key_down(SDL_Scancode sc) const;
    bool key_pressed(SDL_Scancode sc) const;
    bool key_released(SDL_Scancode sc) const;

    // DirectInput DIK_* scancode convenience queries (VA 0x004E6184).
    bool dik_down(uint8_t dik) const { return key_down(dik_to_sdl_scancode(dik)); }
    bool dik_pressed(uint8_t dik) const { return key_pressed(dik_to_sdl_scancode(dik)); }
    bool dik_released(uint8_t dik) const { return key_released(dik_to_sdl_scancode(dik)); }

    // Mouse button edge/level queries.
    bool mouse_down(MouseButton btn) const;
    bool mouse_pressed(MouseButton btn) const;
    bool mouse_released(MouseButton btn) const;

    int32_t mouse_x() const { return mouse_x_; }
    int32_t mouse_y() const { return mouse_y_; }
    int32_t mouse_dx() const { return mouse_dx_; }
    int32_t mouse_dy() const { return mouse_dy_; }
    int32_t wheel_y() const { return wheel_y_; }
    bool quit_requested() const { return quit_requested_; }

    void clear_all();

    // Maps DirectInput DIK_* scancodes (table VA 0x004E6184) to SDL_Scancode.
    static SDL_Scancode dik_to_sdl_scancode(uint8_t dik);

private:
    struct TouchPoint {
        int64_t id = 0;
        bool used = false;
        float x = 0.0f; // normalized 0..1
        float y = 0.0f;
        float start_x = 0.0f;
        float start_y = 0.0f;
    };

    TouchPoint* find_touch(int64_t id);
    TouchPoint* alloc_touch(int64_t id);
    float pinch_distance_px() const;
    void handle_touch_down(const SDL_Event& ev);
    void handle_touch_up(const SDL_Event& ev);
    void handle_touch_motion(const SDL_Event& ev);

    std::array<uint8_t, SDL_NUM_SCANCODES> keys_curr_{};
    std::array<uint8_t, SDL_NUM_SCANCODES> keys_prev_{};
    std::array<uint8_t, static_cast<size_t>(MouseButton::Count)> mouse_curr_{};
    std::array<uint8_t, static_cast<size_t>(MouseButton::Count)> mouse_prev_{};
    int32_t mouse_x_ = 0;
    int32_t mouse_y_ = 0;
    int32_t mouse_dx_ = 0;
    int32_t mouse_dy_ = 0;
    int32_t wheel_y_ = 0;
    bool quit_requested_ = false;

    // Touch state.
    static constexpr size_t kMaxTouches = 4;
    std::array<TouchPoint, kMaxTouches> touches_{};
    int32_t active_fingers_ = 0;     // fingers currently down
    int32_t max_fingers_ = 0;        // peak finger count in the current gesture
    bool touch_suppress_ = false;    // 2+ fingers: ignore SDL's touch->mouse emulation
    bool gesture_moved_ = false;     // any finger dragged past the tap slop (not a tap)
    bool long_press_fired_ = false;  // one right click per long press
    uint32_t gesture_start_ms_ = 0;
    float pinch_last_px_ = 0.0f;
    float pinch_start_px_ = 0.0f;
    float pinch_accum_ = 0.0f;       // sub-notch remainder carried between events
    bool pinch_ref_valid_ = false;
    int32_t surface_w_ = 1;
    int32_t surface_h_ = 1;

    // Right-button pulse: 1 = press on next begin_frame, 2 = release on the one after.
    uint8_t right_pulse_state_ = 0;
};

} // namespace osaka::platform
