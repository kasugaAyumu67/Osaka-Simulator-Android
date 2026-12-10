#include "engine/camera.h"

#include <algorithm>
#include <cmath>

namespace osaka::engine {

bool CameraLimiter::clamp_target(osaka::render::Vec3& target) const {
    bool in_bounds = true;
    if (target.x < min_x) { target.x = min_x; in_bounds = false; }
    if (target.x > max_x) { target.x = max_x; in_bounds = false; }
    if (target.y < min_y) { target.y = min_y; in_bounds = false; }
    if (target.y > max_y) { target.y = max_y; in_bounds = false; }
    if (target.z < min_z) { target.z = min_z; in_bounds = false; }
    if (target.z > max_z) { target.z = max_z; in_bounds = false; }
    return in_bounds;
}

bool CameraLimiter::clamp_zoom(float& zoom) const {
    bool in_bounds = true;
    if (zoom < min_zoom) { zoom = min_zoom; in_bounds = false; }
    if (zoom > max_zoom) { zoom = max_zoom; in_bounds = false; }
    return in_bounds;
}

void RoomCamera::reset() {
    target_ = {0.0f, 80.0f, 0.0f};
    zoom_ = 1200.0f;
    limiter_.clamp_target(target_);
    limiter_.clamp_zoom(zoom_);
}

void RoomCamera::load_from_save(const osaka::platform::SaveData& save) {
    target_ = {save.camera_target[0], save.camera_target[1], save.camera_target[2]};
    zoom_ = save.camera_distance;
    limiter_.clamp_target(target_);
    limiter_.clamp_zoom(zoom_);
}

void RoomCamera::store_to_save(osaka::platform::SaveData& save) const {
    save.camera_distance = zoom_;
    save.camera_target[0] = target_.x;
    save.camera_target[1] = target_.y;
    save.camera_target[2] = target_.z;
}

void RoomCamera::set_target(osaka::render::Vec3 target) {
    target_ = target;
    limiter_.clamp_target(target_);
}

void RoomCamera::set_zoom(float zoom) {
    zoom_ = zoom;
    limiter_.clamp_zoom(zoom_);
}

void RoomCamera::set_free_view(bool enabled) {
    if (enabled && !free_view_) {
        // Derive the orbit from the current eye so switching on does not jump the view.
        const auto eye = eye_position();
        const float vx = eye.x - target_.x;
        const float vy = eye.y - target_.y;
        const float vz = eye.z - target_.z;
        const float radius = std::sqrt(vx * vx + vy * vy + vz * vz);
        orbit_radius_ = std::clamp(radius, kOrbitMinRadius, kOrbitMaxRadius);
        orbit_yaw_ = std::atan2(vz, vx);
        orbit_elev_ = (radius > 1e-4f) ? std::asin(std::clamp(vy / radius, -1.0f, 1.0f)) : 0.3f;
        orbit_elev_ = std::clamp(orbit_elev_, kOrbitMinElev, kOrbitMaxElev);
    }
    free_view_ = enabled;
}

void RoomCamera::apply_manual_input(float drag_dx, float drag_dy, float wheel_delta) {
    if (free_view_) {
        // Free view: drag swings the eye around the target, wheel/pinch dollies in and out.
        if (drag_dx != 0.0f || drag_dy != 0.0f) {
            orbit_yaw_ -= drag_dx * kOrbitYawPerPx;
            orbit_elev_ = std::clamp(orbit_elev_ + drag_dy * kOrbitElevPerPx,
                                     kOrbitMinElev,
                                     kOrbitMaxElev);
        }
        if (wheel_delta != 0.0f) {
            orbit_radius_ = std::clamp(orbit_radius_ * std::exp(-wheel_delta * kOrbitDollyPerNotch),
                                       kOrbitMinRadius,
                                       kOrbitMaxRadius);
        }
        return;
    }

    if (mode_ != CameraMode::Manual) {
        return;
    }

    if (drag_dx != 0.0f || drag_dy != 0.0f) {
        const auto eye = eye_position();
        const auto forward = osaka::render::vec3_normalize(osaka::render::vec3_sub(target_, eye));
        const auto right = osaka::render::vec3_normalize(
            osaka::render::vec3_cross({0.0f, 1.0f, 0.0f}, forward));
        const auto up = osaka::render::vec3_cross(forward, right);

        // Scale pan sensitivity proportionally to current FOV/zoom.
        const float scale = (zoom_ / 1200.0f) * 0.65f;
        target_.x += (-right.x * drag_dx + up.x * drag_dy) * scale;
        target_.y += (-right.y * drag_dx + up.y * drag_dy) * scale;
        target_.z += (-right.z * drag_dx + up.z * drag_dy) * scale;
        limiter_.clamp_target(target_);
    }

    if (wheel_delta != 0.0f) {
        zoom_ -= wheel_delta * 120.0f;
        limiter_.clamp_zoom(zoom_);
    }
}

void RoomCamera::update_auto(osaka::render::Vec3 desired_target,
                             float desired_zoom,
                             float dt_seconds) {
    // Free view never follows Osaka; the orbit stays where the person put it.
    if (free_view_ || mode_ != CameraMode::Auto) {
        return;
    }

    limiter_.clamp_target(desired_target);
    limiter_.clamp_zoom(desired_zoom);

    const float clamped_dt = std::clamp(dt_seconds, 0.0f, 0.1f);
    const float alpha = 1.0f - std::exp(-clamped_dt * 4.5f);
    target_.x += (desired_target.x - target_.x) * alpha;
    target_.y += (desired_target.y - target_.y) * alpha;
    target_.z += (desired_target.z - target_.z) * alpha;
    zoom_ += (desired_zoom - zoom_) * alpha;
    limiter_.clamp_target(target_);
    limiter_.clamp_zoom(zoom_);
}

osaka::render::Vec3 RoomCamera::eye_position() const {
    if (free_view_) {
        const float cos_e = std::cos(orbit_elev_);
        return {target_.x + orbit_radius_ * cos_e * std::cos(orbit_yaw_),
                target_.y + orbit_radius_ * std::sin(orbit_elev_),
                target_.z + orbit_radius_ * cos_e * std::sin(orbit_yaw_)};
    }
    // Matches Camera_SetLookAtAndZoom (VA 0x00409D60).
    const float dx = target_.x - kFixedEyeX;
    const float dz = target_.z - kFixedEyeZ;
    float horiz = std::sqrt(dx * dx + dz * dz);
    if (horiz < kMinHorizDist) {
        horiz = kMinHorizDist;
    }
    const float eye_y = kEyeYNumerator / horiz + kEyeYOffset;
    return {kFixedEyeX, eye_y, kFixedEyeZ};
}

osaka::render::Mat4 RoomCamera::view_matrix() const {
    return osaka::render::mat4_look_at_lh(eye_position(), target_, {0.0f, 1.0f, 0.0f});
}

osaka::render::Mat4 RoomCamera::projection_matrix(float aspect) const {
    const float safe_aspect = (aspect > 1e-4f) ? aspect : 1.0f;
    return osaka::render::mat4_perspective_lh_gl(fov_y_radians(), safe_aspect, kNearPlane, kFarPlane);
}

osaka::render::Mat4 RoomCamera::view_proj_matrix(float aspect) const {
    return osaka::render::mat4_mul(view_matrix(), projection_matrix(aspect));
}

} // namespace osaka::engine
