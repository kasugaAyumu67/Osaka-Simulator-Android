#pragma once

// Room camera controller (Manual + Auto tracking + exact CameraLimiter bounds).
// Reversed from Camera_Ctor (VA 0x0040CEA0 / 0x00409AE0), Camera_SetLookAtAndZoom (VA 0x00409D60),
// CameraLimiter_Ctor (VA 0x0040A200), CameraLimiter_ClampTarget (VA 0x0040A2A0),
// and CameraManual_Update (VA 0x0040CBC0).

#include "platform/save_data.h"
#include "render/math3d.h"

#include <cstdint>

namespace osaka::engine {

enum class CameraMode : uint8_t {
    Manual = 0, // Matches CameraMode=0 in tsu_han.cfg
    Auto = 1,   // Matches CameraMode=1 in tsu_han.cfg
};

struct CameraLimiter {
    // Exact bounds from CameraLimiter_Ctor (VA 0x0040A200).
    float min_x = -500.0f;
    float max_x = 450.0f;
    float min_y = -100.0f;
    float max_y = 300.0f;
    float min_z = -200.0f;
    float max_z = 350.0f;
    float min_zoom = 800.0f;
    float max_zoom = 2700.0f;

    bool clamp_target(osaka::render::Vec3& target) const;
    bool clamp_zoom(float& zoom) const;
};

class RoomCamera {
public:
    // Exact constants from Camera_SetLookAtAndZoom (VA 0x00409D60) and 0x00409AE0.
    static constexpr float kFixedEyeX = 950.0f;
    static constexpr float kFixedEyeZ = 850.0f;
    static constexpr float kMinHorizDist = 500.0f;
    static constexpr float kEyeYNumerator = 650000.0f;
    static constexpr float kEyeYOffset = -50.0f;
    static constexpr float kZoomToFovRad = 0.00026179939f; // 0x3989421D (~pi/12000)
    static constexpr float kNearPlane = 100.0f;            // DAT_0050D29C
    static constexpr float kFarPlane = 10000.0f;           // DAT_0050D2A0

    RoomCamera() = default;

    void reset();
    void load_from_save(const osaka::platform::SaveData& save);
    void store_to_save(osaka::platform::SaveData& save) const;

    void set_mode(CameraMode mode) { mode_ = mode; }
    CameraMode mode() const { return mode_; }

    // Free view (config option): the camera orbits its target freely (drag = rotate,
    // wheel/pinch = dolly) without the room limiter and without auto-tracking Osaka.
    // Enabling it keeps the current eye position, so the picture does not jump.
    void set_free_view(bool enabled);
    bool free_view() const { return free_view_; }

    void set_target(osaka::render::Vec3 target);
    void set_zoom(float zoom);

    // Manual mouse drag pan (dx, dy in pixels) and wheel zoom delta (VA 0x0040CBC0).
    void apply_manual_input(float drag_dx, float drag_dy, float wheel_delta);

    // Smooth auto-camera tracking of Osaka's pelvis (koshi) when mode == Auto.
    void update_auto(osaka::render::Vec3 desired_target, float desired_zoom, float dt_seconds);

    osaka::render::Vec3 eye_position() const;
    osaka::render::Vec3 target() const { return target_; }
    float zoom() const { return zoom_; }
    float fov_y_radians() const { return zoom_ * kZoomToFovRad; }

    osaka::render::Mat4 view_matrix() const;
    osaka::render::Mat4 projection_matrix(float aspect) const;
    osaka::render::Mat4 view_proj_matrix(float aspect) const;

    const CameraLimiter& limiter() const { return limiter_; }

private:
    CameraLimiter limiter_{};
    CameraMode mode_ = CameraMode::Auto;
    osaka::render::Vec3 target_{0.0f, 80.0f, 0.0f};
    float zoom_ = 1200.0f;

    // Free view tuning: radians per pixel of drag, dolly per wheel notch, and limits.
    static constexpr float kOrbitYawPerPx = 0.009f;
    static constexpr float kOrbitElevPerPx = 0.007f;
    static constexpr float kOrbitDollyPerNotch = 0.12f;
    static constexpr float kOrbitMinRadius = 150.0f;
    static constexpr float kOrbitMaxRadius = 6000.0f;
    static constexpr float kOrbitMinElev = -0.25f; // slightly below the target
    static constexpr float kOrbitMaxElev = 1.40f;  // almost straight down

    // Free view orbit state (only used while free_view_ is true).
    bool free_view_ = false;
    float orbit_yaw_ = 0.0f;    // radians around +Y
    float orbit_elev_ = 0.0f;   // radians above the horizon
    float orbit_radius_ = 1300.0f;
};

} // namespace osaka::engine
