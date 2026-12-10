#pragma once

// 3D raycast and picking primitives in Direct3D Left-Handed row-vector convention.
// Supports screen-to-world unprojection and ray intersections against spheres, AABBs, and triangles.

#include "render/math3d.h"

namespace osaka::engine {

struct Ray {
    osaka::render::Vec3 origin{0.0f, 0.0f, 0.0f};
    osaka::render::Vec3 direction{0.0f, 0.0f, 1.0f};
};

// Computes the inverse of a 4x4 matrix via Gauss-Jordan elimination. Returns false if singular.
bool mat4_inverse(const osaka::render::Mat4& in, osaka::render::Mat4& out);

// Unprojects pixel coordinates (screen_x, screen_y) in [0..viewport_w, 0..viewport_h]
// (top-left origin) through inv(view_proj) into a world-space Ray.
bool screen_to_world_ray(float screen_x,
                         float screen_y,
                         float viewport_w,
                         float viewport_h,
                         const osaka::render::Mat4& view_proj,
                         Ray& out_ray);

bool intersect_ray_sphere(const Ray& ray,
                          osaka::render::Vec3 center,
                          float radius,
                          float* out_t = nullptr);

bool intersect_ray_aabb(const Ray& ray,
                        osaka::render::Vec3 box_min,
                        osaka::render::Vec3 box_max,
                        float* out_t = nullptr);

bool intersect_ray_triangle(const Ray& ray,
                            osaka::render::Vec3 v0,
                            osaka::render::Vec3 v1,
                            osaka::render::Vec3 v2,
                            float* out_t = nullptr);

} // namespace osaka::engine
