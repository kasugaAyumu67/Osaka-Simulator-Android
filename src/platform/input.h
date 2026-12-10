#pragma once

// Portable keyboard and mouse state manager replacing DirectInput 8 (Input_InitDirectInput8 VA 0x00467830,
// Input_InitKeyboard VA 0x00466A70, Input_InitMouse VA 0x00466F30, Input_PollAll VA 0x00467CF0,
// DIK->VK mapping table VA 0x004E6184).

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

    // Processes a single SDL_Event (keyboard, mouse motion/buttons/wheel, quit).
    void handle_event(const SDL_Event& ev);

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
    // Touch: number of fingers currently down (SDL_FINGERDOWN/UP).
    int32_t active_fingers_ = 0;
    // Two-finger tap is delivered as one right-button press: 1 = press next frame, 2 = release next frame.
    uint8_t right_pulse_state_ = 0;
};

} // namespace osaka::platform
