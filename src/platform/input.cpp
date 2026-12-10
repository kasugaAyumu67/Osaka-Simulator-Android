#include "platform/input.h"

#include <SDL_mouse.h>
#include <SDL_timer.h>
#include <SDL_touch.h>

#include <cmath>

namespace osaka::platform {

namespace {

// Tuning, in phone pixels / milliseconds.
constexpr uint32_t kLongPressMs = 450;     // hold still this long = right click
constexpr uint32_t kTwoFingerTapMs = 350;  // two fingers lifted this fast, unmoved = right click
constexpr float kTapSlopPx = 14.0f;        // drift allowed before a touch counts as a drag/pinch
constexpr float kPinchPxPerNotch = 50.0f;  // finger spread that equals one mouse-wheel notch

int map_sdl_mouse_button(uint8_t sdl_btn) {
    switch (sdl_btn) {
    case SDL_BUTTON_LEFT:
        return static_cast<int>(MouseButton::Left);
    case SDL_BUTTON_RIGHT:
        return static_cast<int>(MouseButton::Right);
    case SDL_BUTTON_MIDDLE:
        return static_cast<int>(MouseButton::Middle);
    default:
        return -1;
    }
}

} // namespace

void InputState::begin_frame() {
    keys_prev_ = keys_curr_;
    mouse_prev_ = mouse_curr_;

    // Long press = right click. Fires while the finger is still down, so it does not
    // wait for the release. Only for a single, unmoved finger (a drag is camera orbit).
    if (active_fingers_ == 1 && !long_press_fired_ && !gesture_moved_ && !touch_suppress_ &&
        SDL_GetTicks() - gesture_start_ms_ >= kLongPressMs) {
        long_press_fired_ = true;
        right_pulse_state_ = 1u;
    }

    if (right_pulse_state_ == 1u) {
        mouse_curr_[static_cast<size_t>(MouseButton::Right)] = 1u;
        right_pulse_state_ = 2u;
    } else if (right_pulse_state_ == 2u) {
        mouse_curr_[static_cast<size_t>(MouseButton::Right)] = 0u;
        right_pulse_state_ = 0u;
    }
    mouse_dx_ = 0;
    mouse_dy_ = 0;
    wheel_y_ = 0;
    quit_requested_ = false;
}

void InputState::set_surface_size(int32_t w, int32_t h) {
    surface_w_ = (w > 0) ? w : 1;
    surface_h_ = (h > 0) ? h : 1;
}

InputState::TouchPoint* InputState::find_touch(int64_t id) {
    for (auto& t : touches_) {
        if (t.used && t.id == id) {
            return &t;
        }
    }
    return nullptr;
}

InputState::TouchPoint* InputState::alloc_touch(int64_t id) {
    for (auto& t : touches_) {
        if (!t.used) {
            t = TouchPoint{};
            t.id = id;
            t.used = true;
            return &t;
        }
    }
    return nullptr;
}

float InputState::pinch_distance_px() const {
    // Distance between the first two fingers that are down, in phone pixels.
    const TouchPoint* a = nullptr;
    const TouchPoint* b = nullptr;
    for (const auto& t : touches_) {
        if (!t.used) {
            continue;
        }
        if (a == nullptr) {
            a = &t;
        } else {
            b = &t;
            break;
        }
    }
    if (a == nullptr || b == nullptr) {
        return 0.0f;
    }
    const float dx = (a->x - b->x) * static_cast<float>(surface_w_);
    const float dy = (a->y - b->y) * static_cast<float>(surface_h_);
    return std::sqrt(dx * dx + dy * dy);
}

void InputState::handle_touch_down(const SDL_Event& ev) {
    TouchPoint* t = alloc_touch(static_cast<int64_t>(ev.tfinger.fingerId));
    if (t != nullptr) {
        t->x = ev.tfinger.x;
        t->y = ev.tfinger.y;
        t->start_x = t->x;
        t->start_y = t->y;
    }

    ++active_fingers_;
    if (active_fingers_ == 1) {
        // A new gesture starts with the first finger.
        gesture_start_ms_ = SDL_GetTicks();
        gesture_moved_ = false;
        long_press_fired_ = false;
        max_fingers_ = 1;
        pinch_accum_ = 0.0f;
        pinch_ref_valid_ = false;
    } else if (active_fingers_ >= 2) {
        if (active_fingers_ > max_fingers_) {
            max_fingers_ = active_fingers_;
        }
        if (!touch_suppress_) {
            // The first finger was already emulated as a left click/drag. Release it, and
            // ignore SDL's touch->mouse events until every finger is up, so the pinch never
            // orbits the camera or presses a dialog button.
            touch_suppress_ = true;
            mouse_curr_[static_cast<size_t>(MouseButton::Left)] = 0u;
        }
        pinch_last_px_ = pinch_distance_px();
        pinch_start_px_ = pinch_last_px_;
        pinch_ref_valid_ = true;
    }
}

void InputState::handle_touch_up(const SDL_Event& ev) {
    if (TouchPoint* t = find_touch(static_cast<int64_t>(ev.tfinger.fingerId))) {
        t->used = false;
    }
    if (active_fingers_ > 0) {
        --active_fingers_;
    }
    if (active_fingers_ == 0) {
        // Two-finger tap (both fingers lifted quickly, no pinch) = right click.
        const uint32_t duration = SDL_GetTicks() - gesture_start_ms_;
        if (max_fingers_ == 2 && !gesture_moved_ && duration < kTwoFingerTapMs) {
            right_pulse_state_ = 1u;
        }
        touch_suppress_ = false;
        pinch_ref_valid_ = false;
    }
}

void InputState::handle_touch_motion(const SDL_Event& ev) {
    TouchPoint* t = find_touch(static_cast<int64_t>(ev.tfinger.fingerId));
    if (t != nullptr) {
        t->x = ev.tfinger.x;
        t->y = ev.tfinger.y;
        const float dx = (t->x - t->start_x) * static_cast<float>(surface_w_);
        const float dy = (t->y - t->start_y) * static_cast<float>(surface_h_);
        if (std::sqrt(dx * dx + dy * dy) > kTapSlopPx) {
            gesture_moved_ = true;
        }
    }

    if (active_fingers_ >= 2 && pinch_ref_valid_) {
        const float now_px = pinch_distance_px();
        const float delta = now_px - pinch_last_px_;
        pinch_last_px_ = now_px;
        if (std::fabs(now_px - pinch_start_px_) > kTapSlopPx) {
            gesture_moved_ = true;
        }
        // Spreading the fingers apart zooms in, like rolling the wheel forward.
        pinch_accum_ += delta / kPinchPxPerNotch;
        const auto whole = static_cast<int32_t>(pinch_accum_);
        if (whole != 0) {
            wheel_y_ += whole;
            pinch_accum_ -= static_cast<float>(whole);
        }
    }
}

void InputState::handle_event(const SDL_Event& ev) {
    switch (ev.type) {
    case SDL_QUIT:
        quit_requested_ = true;
        break;
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        // Android's Back button arrives as AC_BACK; it behaves like Escape (close menu / exit).
        SDL_Scancode sc = ev.key.keysym.scancode;
        if (sc == SDL_SCANCODE_AC_BACK) {
            sc = SDL_SCANCODE_ESCAPE;
        }
        if (sc >= 0 && sc < SDL_NUM_SCANCODES) {
            keys_curr_[static_cast<size_t>(sc)] = (ev.type == SDL_KEYDOWN) ? 1u : 0u;
        }
        break;
    }
    case SDL_FINGERDOWN:
        handle_touch_down(ev);
        break;
    case SDL_FINGERUP:
        handle_touch_up(ev);
        break;
    case SDL_FINGERMOTION:
        handle_touch_motion(ev);
        break;
    case SDL_MOUSEMOTION: {
        mouse_x_ = ev.motion.x;
        mouse_y_ = ev.motion.y;
        // Touch-emulated motion would orbit the camera during a pinch: drop it.
        if (touch_suppress_ && ev.motion.which == SDL_TOUCH_MOUSEID) {
            break;
        }
        mouse_dx_ += ev.motion.xrel;
        mouse_dy_ += ev.motion.yrel;
        break;
    }
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
        mouse_x_ = ev.button.x;
        mouse_y_ = ev.button.y;
        if (touch_suppress_ && ev.button.which == SDL_TOUCH_MOUSEID) {
            break;
        }
        const int idx = map_sdl_mouse_button(ev.button.button);
        if (idx >= 0) {
            mouse_curr_[static_cast<size_t>(idx)] = (ev.type == SDL_MOUSEBUTTONDOWN) ? 1u : 0u;
        }
        break;
    }
    case SDL_MOUSEWHEEL:
        wheel_y_ += ev.wheel.y;
        break;
    default:
        break;
    }
}

bool InputState::key_down(SDL_Scancode sc) const {
    if (sc <= SDL_SCANCODE_UNKNOWN || sc >= SDL_NUM_SCANCODES) {
        return false;
    }
    return keys_curr_[static_cast<size_t>(sc)] != 0u;
}

bool InputState::key_pressed(SDL_Scancode sc) const {
    if (sc <= SDL_SCANCODE_UNKNOWN || sc >= SDL_NUM_SCANCODES) {
        return false;
    }
    const size_t idx = static_cast<size_t>(sc);
    return keys_curr_[idx] != 0u && keys_prev_[idx] == 0u;
}

bool InputState::key_released(SDL_Scancode sc) const {
    if (sc <= SDL_SCANCODE_UNKNOWN || sc >= SDL_NUM_SCANCODES) {
        return false;
    }
    const size_t idx = static_cast<size_t>(sc);
    return keys_curr_[idx] == 0u && keys_prev_[idx] != 0u;
}

bool InputState::mouse_down(MouseButton btn) const {
    const size_t idx = static_cast<size_t>(btn);
    return (idx < mouse_curr_.size()) && (mouse_curr_[idx] != 0u);
}

bool InputState::mouse_pressed(MouseButton btn) const {
    const size_t idx = static_cast<size_t>(btn);
    return (idx < mouse_curr_.size()) && (mouse_curr_[idx] != 0u) && (mouse_prev_[idx] == 0u);
}

bool InputState::mouse_released(MouseButton btn) const {
    const size_t idx = static_cast<size_t>(btn);
    return (idx < mouse_curr_.size()) && (mouse_curr_[idx] == 0u) && (mouse_prev_[idx] != 0u);
}

void InputState::clear_all() {
    keys_curr_.fill(0u);
    keys_prev_.fill(0u);
    mouse_curr_.fill(0u);
    mouse_prev_.fill(0u);
    mouse_dx_ = 0;
    mouse_dy_ = 0;
    wheel_y_ = 0;
    quit_requested_ = false;
    touches_.fill(TouchPoint{});
    active_fingers_ = 0;
    max_fingers_ = 0;
    touch_suppress_ = false;
    gesture_moved_ = false;
    long_press_fired_ = false;
    pinch_accum_ = 0.0f;
    pinch_ref_valid_ = false;
    right_pulse_state_ = 0u;
}

SDL_Scancode InputState::dik_to_sdl_scancode(uint8_t dik) {
    // Matches the DIK_* scan codes mapped in VA 0x004E6184.
    switch (dik) {
    case 0x01: return SDL_SCANCODE_ESCAPE;
    case 0x02: return SDL_SCANCODE_1;
    case 0x03: return SDL_SCANCODE_2;
    case 0x04: return SDL_SCANCODE_3;
    case 0x05: return SDL_SCANCODE_4;
    case 0x06: return SDL_SCANCODE_5;
    case 0x07: return SDL_SCANCODE_6;
    case 0x08: return SDL_SCANCODE_7;
    case 0x09: return SDL_SCANCODE_8;
    case 0x0A: return SDL_SCANCODE_9;
    case 0x0B: return SDL_SCANCODE_0;
    case 0x0E: return SDL_SCANCODE_BACKSPACE;
    case 0x0F: return SDL_SCANCODE_TAB;
    case 0x10: return SDL_SCANCODE_Q;
    case 0x11: return SDL_SCANCODE_W;
    case 0x12: return SDL_SCANCODE_E;
    case 0x13: return SDL_SCANCODE_R;
    case 0x14: return SDL_SCANCODE_T;
    case 0x15: return SDL_SCANCODE_Y;
    case 0x16: return SDL_SCANCODE_U;
    case 0x17: return SDL_SCANCODE_I;
    case 0x18: return SDL_SCANCODE_O;
    case 0x19: return SDL_SCANCODE_P;
    case 0x1C: return SDL_SCANCODE_RETURN;
    case 0x1D: return SDL_SCANCODE_LCTRL;
    case 0x1E: return SDL_SCANCODE_A;
    case 0x1F: return SDL_SCANCODE_S;
    case 0x20: return SDL_SCANCODE_D;
    case 0x21: return SDL_SCANCODE_F;
    case 0x22: return SDL_SCANCODE_G;
    case 0x23: return SDL_SCANCODE_H;
    case 0x24: return SDL_SCANCODE_J;
    case 0x25: return SDL_SCANCODE_K;
    case 0x26: return SDL_SCANCODE_L;
    case 0x2A: return SDL_SCANCODE_LSHIFT;
    case 0x2C: return SDL_SCANCODE_Z;
    case 0x2D: return SDL_SCANCODE_X;
    case 0x2E: return SDL_SCANCODE_C;
    case 0x2F: return SDL_SCANCODE_V;
    case 0x30: return SDL_SCANCODE_B;
    case 0x31: return SDL_SCANCODE_N;
    case 0x32: return SDL_SCANCODE_M;
    case 0x36: return SDL_SCANCODE_RSHIFT;
    case 0x38: return SDL_SCANCODE_LALT;
    case 0x39: return SDL_SCANCODE_SPACE;
    case 0x3B: return SDL_SCANCODE_F1;
    case 0x3C: return SDL_SCANCODE_F2;
    case 0x3D: return SDL_SCANCODE_F3;
    case 0x3E: return SDL_SCANCODE_F4;
    case 0x3F: return SDL_SCANCODE_F5;
    case 0x40: return SDL_SCANCODE_F6;
    case 0x41: return SDL_SCANCODE_F7;
    case 0x42: return SDL_SCANCODE_F8;
    case 0x43: return SDL_SCANCODE_F9;
    case 0x44: return SDL_SCANCODE_F10;
    case 0x57: return SDL_SCANCODE_F11;
    case 0x58: return SDL_SCANCODE_F12;
    case 0x9C: return SDL_SCANCODE_KP_ENTER;
    case 0x9D: return SDL_SCANCODE_RCTRL;
    case 0xB8: return SDL_SCANCODE_RALT;
    case 0xC7: return SDL_SCANCODE_HOME;
    case 0xC8: return SDL_SCANCODE_UP;
    case 0xC9: return SDL_SCANCODE_PAGEUP;
    case 0xCB: return SDL_SCANCODE_LEFT;
    case 0xCD: return SDL_SCANCODE_RIGHT;
    case 0xCF: return SDL_SCANCODE_END;
    case 0xD0: return SDL_SCANCODE_DOWN;
    case 0xD1: return SDL_SCANCODE_PAGEDOWN;
    case 0xD2: return SDL_SCANCODE_INSERT;
    case 0xD3: return SDL_SCANCODE_DELETE;
    default:   return SDL_SCANCODE_UNKNOWN;
    }
}

} // namespace osaka::platform
