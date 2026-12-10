#include "engine/raycast.h"

#include <algorithm>
#include <cmath>

namespace osaka::engine {

namespace {

osaka::render::Vec4 transform_vec4_lh(osaka::render::Vec4 v, const osaka::render::Mat4& m) {
    return {
        v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + v.w * m.m[3][0],
        v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + v.w * m.m[3][1],
        v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + v.w * m.m[3][2],
        v.x * m.m[0][3] + v.y * m.m[1][3] + v.z * m.m[2][3] + v.w * m.m[3][3],
    };
}

} // namespace

bool mat4_inverse(const osaka::render::Mat4& in, osaka::render::Mat4& out) {
    double a[4][8]{};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            a[r][c] = static_cast<double>(in.m[r][c]);
            a[r][c + 4] = (r == c) ? 1.0 : 0.0;
        }
    }

    for (int col = 0; col < 4; ++col) {
        int pivot = col;
        double max_val = std::fabs(a[col][col]);
        for (int r = col + 1; r < 4; ++r) {
            const double v = std::fabs(a[r][col]);
            if (v > max_val) {
                max_val = v;
                pivot = r;
            }
        }
        if (max_val < 1e-12) {
            return false;
        }
        if (pivot != col) {
            for (int c = 0; c < 8; ++c) {
                std::swap(a[col][c], a[pivot][c]);
            }
        }
        const double inv_p = 1.0 / a[col][col];
        for (int c = 0; c < 8; ++c) {
            a[col][c] *= inv_p;
        }
        for (int r = 0; r < 4; ++r) {
            if (r == col) {
                continue;
            }
            const double factor = a[r][col];
            for (int c = 0; c < 8; ++c) {
                a[r][c] -= factor * a[col][c];
            }
        }
    }

    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            out.m[r][c] = static_cast<float>(a[r][c + 4]);
        }
    }
    return true;
}

bool screen_to_world_ray(float screen_x,
                         float screen_y,
                         float viewport_w,
                         float viewport_h,
                         const osaka::render::Mat4& view_proj,
                         Ray& out_ray) {
    if (viewport_w <= 0.0f || viewport_h <= 0.0f) {
        return false;
    }
    osaka::render::Mat4 inv_vp{};
    if (!mat4_inverse(view_proj, inv_vp)) {
        return false;
    }

    const float ndc_x = (2.0f * screen_x) / viewport_w - 1.0f;
    const float ndc_y = 1.0f - (2.0f * screen_y) / viewport_h;

    const auto near_h = transform_vec4_lh({ndc_x, ndc_y, -1.0f, 1.0f}, inv_vp);
    const auto far_h = transform_vec4_lh({ndc_x, ndc_y, 1.0f, 1.0f}, inv_vp);
    if (std::fabs(near_h.w) < 1e-7f || std::fabs(far_h.w) < 1e-7f) {
        return false;
    }

    const osaka::render::Vec3 p_near{near_h.x / near_h.w, near_h.y / near_h.w, near_h.z / near_h.w};
    const osaka::render::Vec3 p_far{far_h.x / far_h.w, far_h.y / far_h.w, far_h.z / far_h.w};

    out_ray.origin = p_near;
    out_ray.direction = osaka::render::vec3_normalize(osaka::render::vec3_sub(p_far, p_near));
    return true;
}

bool intersect_ray_sphere(const Ray& ray,
                          osaka::render::Vec3 center,
                          float radius,
                          float* out_t) {
    if (radius < 0.0f) {
        return false;
    }
    const auto oc = osaka::render::vec3_sub(ray.origin, center);
    const float b = osaka::render::vec3_dot(oc, ray.direction);
    const float c = osaka::render::vec3_dot(oc, oc) - radius * radius;
    const float disc = b * b - c;
    if (disc < 0.0f) {
        return false;
    }
    const float sqrt_d = std::sqrt(disc);
    float t = -b - sqrt_d;
    if (t < 0.0f) {
        t = -b + sqrt_d;
        if (t < 0.0f) {
            return false;
        }
    }
    if (out_t != nullptr) {
        *out_t = t;
    }
    return true;
}

bool intersect_ray_aabb(const Ray& ray,
                        osaka::render::Vec3 box_min,
                        osaka::render::Vec3 box_max,
                        float* out_t) {
    float tmin = 0.0f;
    float tmax = 1e30f;

    const float orig[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float dir[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
    const float bmin[3] = {box_min.x, box_min.y, box_min.z};
    const float bmax[3] = {box_max.x, box_max.y, box_max.z};

    for (int i = 0; i < 3; ++i) {
        if (std::fabs(dir[i]) < 1e-8f) {
            if (orig[i] < bmin[i] || orig[i] > bmax[i]) {
                return false;
            }
        } else {
            const float inv_d = 1.0f / dir[i];
            float t1 = (bmin[i] - orig[i]) * inv_d;
            float t2 = (bmax[i] - orig[i]) * inv_d;
            if (t1 > t2) {
                std::swap(t1, t2);
            }
            tmin = std::max(tmin, t1);
            tmax = std::min(tmax, t2);
            if (tmin > tmax) {
                return false;
            }
        }
    }

    if (out_t != nullptr) {
        *out_t = tmin;
    }
    return true;
}

bool intersect_ray_triangle(const Ray& ray,
                            osaka::render::Vec3 v0,
                            osaka::render::Vec3 v1,
                            osaka::render::Vec3 v2,
                            float* out_t) {
    constexpr float kEps = 1e-6f;
    const auto e1 = osaka::render::vec3_sub(v1, v0);
    const auto e2 = osaka::render::vec3_sub(v2, v0);
    const auto h = osaka::render::vec3_cross(ray.direction, e2);
    const float a = osaka::render::vec3_dot(e1, h);
    if (std::fabs(a) < kEps) {
        return false;
    }
    const float f = 1.0f / a;
    const auto s = osaka::render::vec3_sub(ray.origin, v0);
    const float u = f * osaka::render::vec3_dot(s, h);
    if (u < 0.0f || u > 1.0f) {
        return false;
    }
    const auto q = osaka::render::vec3_cross(s, e1);
    const float v = f * osaka::render::vec3_dot(ray.direction, q);
    if (v < 0.0f || u + v > 1.0f) {
        return false;
    }
    const float t = f * osaka::render::vec3_dot(e2, q);
    if (t <= kEps) {
        return false;
    }
    if (out_t != nullptr) {
        *out_t = t;
    }
    return true;
}

} // namespace osaka::engine
