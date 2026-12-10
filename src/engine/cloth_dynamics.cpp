#include "engine/cloth_dynamics.h"

#include <algorithm>
#include <cmath>

namespace osaka::engine {

namespace {

osaka::render::Vec3 transform_point_lh(const float p[3], const osaka::render::Mat4& m) {
    return {
        p[0] * m.m[0][0] + p[1] * m.m[1][0] + p[2] * m.m[2][0] + m.m[3][0],
        p[0] * m.m[0][1] + p[1] * m.m[1][1] + p[2] * m.m[2][1] + m.m[3][1],
        p[0] * m.m[0][2] + p[1] * m.m[1][2] + p[2] * m.m[2][2] + m.m[3][2],
    };
}

osaka::render::Vec3 transform_dir_lh(const float n[3], const osaka::render::Mat4& m) {
    return {
        n[0] * m.m[0][0] + n[1] * m.m[1][0] + n[2] * m.m[2][0],
        n[0] * m.m[0][1] + n[1] * m.m[1][1] + n[2] * m.m[2][1],
        n[0] * m.m[0][2] + n[1] * m.m[1][2] + n[2] * m.m[2][2],
    };
}

float vec3_len(osaka::render::Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

constexpr float kSeamWeldEpsilon = 1e-4f; // Matches _DAT_004E4374 in VA 0x00474600

} // namespace

bool ClothSimulator::init(const osaka::hg::HgGeometry& geom,
                          const osaka::hg::HgMaterial& mat,
                          const ClothParams& params) {
    params_ = params;
    rest_verts_ = geom.vertices;
    dynamics_bone_index_ = mat.dynamics_bone_index;

    const size_t n = rest_verts_.size();
    cur_pos_.resize(n);
    prev_pos_.resize(n);
    cur_normal_.resize(n);
    dynamic_weights_.assign(n, 0.0f);
    pinned_count_ = 0;

    for (size_t i = 0; i < n; ++i) {
        const auto& v = rest_verts_[i];
        cur_pos_[i] = {v.pos[0], v.pos[1], v.pos[2]};
        prev_pos_[i] = cur_pos_[i];
        cur_normal_[i] = {v.normal[0], v.normal[1], v.normal[2]};

        // Matches Hg_ClothMaterial_Update (VA 0x0046B7C0): locate vertex weight on DynamicsBone.
        float dyn_w = 0.0f;
        if (dynamics_bone_index_ >= 0 && v.weight_count > 0) {
            const uint8_t wc = std::min<uint8_t>(v.weight_count, 4u);
            for (uint8_t k = 0; k < wc; ++k) {
                if (static_cast<int32_t>(v.bone_indices[k]) == dynamics_bone_index_) {
                    dyn_w = std::clamp(v.weights[k], 0.0f, 1.0f);
                    break;
                }
            }
        } else if (dynamics_bone_index_ < 0) {
            // Unskinned synthetic cloth: treat top row / zero-weight vertices as pinned if specified.
            dyn_w = (v.weight_count > 0) ? std::clamp(v.weights[0], 0.0f, 1.0f) : 1.0f;
        }
        dynamic_weights_[i] = dyn_w;
        if (dyn_w <= 1e-5f) {
            ++pinned_count_;
        }
    }

    springs_.clear();
    springs_.reserve(mat.springs.size());
    seam_weld_count_ = 0;
    for (const auto& sc : mat.springs) {
        if (sc.vertex_a < 0 || sc.vertex_b < 0 ||
            static_cast<size_t>(sc.vertex_a) >= n ||
            static_cast<size_t>(sc.vertex_b) >= n) {
            continue;
        }
        ClothSpring sp{};
        sp.a = static_cast<uint32_t>(sc.vertex_a);
        sp.b = static_cast<uint32_t>(sc.vertex_b);
        sp.half_stiffness = std::clamp(sc.rest_weight, 0.0f, 1.0f) * 0.5f;
        sp.rest_length = vec3_len(osaka::render::vec3_sub(cur_pos_[sp.a], cur_pos_[sp.b]));
        if (sp.rest_length <= kSeamWeldEpsilon) {
            ++seam_weld_count_;
        }
        springs_.push_back(sp);
    }

    return n > 0u;
}

void ClothSimulator::reset() {
    for (size_t i = 0; i < rest_verts_.size(); ++i) {
        const auto& v = rest_verts_[i];
        cur_pos_[i] = {v.pos[0], v.pos[1], v.pos[2]};
        prev_pos_[i] = cur_pos_[i];
        cur_normal_[i] = {v.normal[0], v.normal[1], v.normal[2]};
    }
}

void ClothSimulator::step_unskinned(float dt_seconds, bool hirahira_enabled) {
    step(dt_seconds, {}, hirahira_enabled);
}

void ClothSimulator::step(float dt_seconds,
                          std::span<const osaka::render::Mat4> bone_palette,
                          bool hirahira_enabled) {
    const size_t n = rest_verts_.size();
    if (n == 0u) {
        return;
    }

    // 1. Compute reference skinned pose (matching Hg_ClothMaterial_Update VA 0x0046B7C0).
    std::vector<osaka::render::Vec3> skinned_pos(n);
    const bool has_palette = !bone_palette.empty();
    for (size_t i = 0; i < n; ++i) {
        const auto& v = rest_verts_[i];
        if (!has_palette || v.weight_count == 0u) {
            skinned_pos[i] = {v.pos[0], v.pos[1], v.pos[2]};
            cur_normal_[i] = {v.normal[0], v.normal[1], v.normal[2]};
            continue;
        }
        osaka::render::Vec3 p_acc{0.0f, 0.0f, 0.0f};
        osaka::render::Vec3 n_acc{0.0f, 0.0f, 0.0f};
        const uint8_t wc = std::min<uint8_t>(v.weight_count, 4u);
        float w_sum = 0.0f;
        for (uint8_t k = 0; k < wc; ++k) {
            const float w = v.weights[k];
            if (w <= 0.0f) {
                continue;
            }
            const size_t bi = v.bone_indices[k];
            if (bi >= bone_palette.size()) {
                continue;
            }
            const auto tp = transform_point_lh(v.pos, bone_palette[bi]);
            const auto tn = transform_dir_lh(v.normal, bone_palette[bi]);
            p_acc.x += tp.x * w;
            p_acc.y += tp.y * w;
            p_acc.z += tp.z * w;
            n_acc.x += tn.x * w;
            n_acc.y += tn.y * w;
            n_acc.z += tn.z * w;
            w_sum += w;
        }
        if (w_sum > 1e-5f) {
            const float inv_w = 1.0f / w_sum;
            skinned_pos[i] = {p_acc.x * inv_w, p_acc.y * inv_w, p_acc.z * inv_w};
            cur_normal_[i] = osaka::render::vec3_normalize(n_acc);
        } else {
            skinned_pos[i] = {v.pos[0], v.pos[1], v.pos[2]};
            cur_normal_[i] = {v.normal[0], v.normal[1], v.normal[2]};
        }
    }

    if (!hirahira_enabled) {
        cur_pos_ = skinned_pos;
        prev_pos_ = skinned_pos;
        return;
    }

    // Clamp dt to protect Verlet stability against frame hitches.
    const float clamped_dt = std::clamp(dt_seconds, 0.0f, 1.0f / 15.0f);
    const float step_scale = clamped_dt * 30.0f; // Reference solver runs at 30Hz ticks
    const float inv_mass = (params_.mass_divisor > 1e-4f) ? (1.0f / params_.mass_divisor) : 0.2f;
    const float damp = std::clamp(params_.damping, 0.0f, 0.99f);
    const float max_disp = std::max(0.1f, params_.max_step_displacement);

    // 2. Verlet integration (Hg_ClothSim_StepVerlet VA 0x004741A0).
    for (size_t i = 0; i < n; ++i) {
        const float dyn_w = dynamic_weights_[i];
        if (dyn_w <= 1e-5f) {
            cur_pos_[i] = skinned_pos[i];
            prev_pos_[i] = skinned_pos[i];
            continue;
        }

        const auto cur = cur_pos_[i];
        const auto prev = prev_pos_[i];
        prev_pos_[i] = cur;

        osaka::render::Vec3 vel = {
            (cur.x - prev.x) * damp,
            (cur.y - prev.y) * damp,
            (cur.z - prev.z) * damp,
        };
        const float acc_scale = inv_mass * step_scale * step_scale;
        osaka::render::Vec3 disp = {
            vel.x + params_.gravity.x * acc_scale,
            vel.y + params_.gravity.y * acc_scale,
            vel.z + params_.gravity.z * acc_scale,
        };

        const float dlen = vec3_len(disp);
        if (dlen > max_disp) {
            const float s = max_disp / dlen;
            disp.x *= s;
            disp.y *= s;
            disp.z *= s;
        }

        cur_pos_[i] = {cur.x + disp.x, cur.y + disp.y, cur.z + disp.z};
    }

    // 3. Distance constraint relaxation (VA 0x004741A0).
    const int iters = std::max(1, params_.solver_iterations);
    for (int it = 0; it < iters; ++it) {
        for (const auto& sp : springs_) {
            if (sp.rest_length <= kSeamWeldEpsilon) {
                continue;
            }
            const auto diff = osaka::render::vec3_sub(cur_pos_[sp.a], cur_pos_[sp.b]);
            const float dist = vec3_len(diff);
            if (dist <= 1e-6f) {
                continue;
            }
            const float corr = ((sp.rest_length - dist) / dist) * sp.half_stiffness;
            const bool pin_a = (dynamic_weights_[sp.a] <= 1e-5f);
            const bool pin_b = (dynamic_weights_[sp.b] <= 1e-5f);
            if (pin_a && pin_b) {
                continue;
            }
            if (pin_a) {
                cur_pos_[sp.b].x -= diff.x * (corr * 2.0f);
                cur_pos_[sp.b].y -= diff.y * (corr * 2.0f);
                cur_pos_[sp.b].z -= diff.z * (corr * 2.0f);
            } else if (pin_b) {
                cur_pos_[sp.a].x += diff.x * (corr * 2.0f);
                cur_pos_[sp.a].y += diff.y * (corr * 2.0f);
                cur_pos_[sp.a].z += diff.z * (corr * 2.0f);
            } else {
                cur_pos_[sp.a].x += diff.x * corr;
                cur_pos_[sp.a].y += diff.y * corr;
                cur_pos_[sp.a].z += diff.z * corr;
                cur_pos_[sp.b].x -= diff.x * corr;
                cur_pos_[sp.b].y -= diff.y * corr;
                cur_pos_[sp.b].z -= diff.z * corr;
            }
        }
    }

    // 4. Weld UV-seam duplicates (Hg_ClothSim_WeldSeamSprings VA 0x00474600).
    for (const auto& sp : springs_) {
        if (sp.rest_length <= kSeamWeldEpsilon) {
            cur_pos_[sp.a] = cur_pos_[sp.b];
        }
    }

    // 5. Blend partially-dynamic vertices back toward skinned pose (VA 0x0046B7C0).
    for (size_t i = 0; i < n; ++i) {
        const float w = dynamic_weights_[i];
        if (w <= 1e-5f) {
            cur_pos_[i] = skinned_pos[i];
        } else if (w < 0.9999f) {
            const float inv = 1.0f - w;
            cur_pos_[i].x = cur_pos_[i].x * w + skinned_pos[i].x * inv;
            cur_pos_[i].y = cur_pos_[i].y * w + skinned_pos[i].y * inv;
            cur_pos_[i].z = cur_pos_[i].z * w + skinned_pos[i].z * inv;
        }
    }
}

bool ClothSimulator::is_numerically_stable(float max_abs_coord) const {
    for (const auto& p : cur_pos_) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
            std::fabs(p.x) > max_abs_coord || std::fabs(p.y) > max_abs_coord ||
            std::fabs(p.z) > max_abs_coord) {
            return false;
        }
    }
    for (const auto& n : cur_normal_) {
        if (!std::isfinite(n.x) || !std::isfinite(n.y) || !std::isfinite(n.z)) {
            return false;
        }
    }
    return true;
}

} // namespace osaka::engine
