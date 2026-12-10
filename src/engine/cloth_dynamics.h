#pragma once

// Hirahira cloth dynamics simulator (Verlet integration + Jakobsen distance constraints
// + DynamicsBone hybrid skinning + zero-length UV-seam welding).
// Reversed from Hg_ClothSim_Ctor (VA 0x00473DE0), Hg_ClothSim_AddSpring (VA 0x00473F80),
// Hg_ClothSim_StepVerlet (VA 0x004741A0), Hg_ClothSim_WeldSeamSprings (VA 0x00474600),
// and Hg_ClothMaterial_Update (VA 0x0046B7C0).

#include "hg/hg_types.h"
#include "render/math3d.h"

#include <cstdint>
#include <span>
#include <vector>

namespace osaka::engine {

struct ClothParams {
    // Original defaults from Hg_ClothSim_Ctor (VA 0x00473DE0):
    // gravity.y = -0.8166667f (0xBF511111), mass_divisor = 5.0f.
    osaka::render::Vec3 gravity = {0.0f, -0.8166667f, 0.0f};
    float mass_divisor = 5.0f;
    float damping = 0.88f;
    float max_step_displacement = 25.0f; // Stability clamp against sudden animation teleports
    int solver_iterations = 2;
};

struct ClothSpring {
    uint32_t a = 0;
    uint32_t b = 0;
    float half_stiffness = 0.5f; // stiffness * 0.5f (VA 0x00473F80)
    float rest_length = 0.0f;
};

class ClothSimulator {
public:
    // Initializes particles and springs from an HgGeometry and its dynamic HgMaterial
    // (e.g. DYNAMICSCLOTHPINK.hgm / DYNAMICSCLOTHBLUE.hgm, shader_type 6..8).
    bool init(const osaka::hg::HgGeometry& geom,
              const osaka::hg::HgMaterial& mat,
              const ClothParams& params = {});

    // Resets all particles to rest positions with zero velocity.
    void reset();

    // Advances simulation by 1 step (dt normalized to 30Hz ticks) using optional skinned bone
    // palette. When hirahira_enabled == false, vertices follow rigid skinning without Verlet drift.
    void step(float dt_seconds,
              std::span<const osaka::render::Mat4> bone_palette,
              bool hirahira_enabled = true);

    // Convenience step without skinning (fixed world root, useful for isolated unit tests).
    void step_unskinned(float dt_seconds, bool hirahira_enabled = true);

    void set_params(const ClothParams& params) { params_ = params; }
    const ClothParams& params() const { return params_; }

    size_t particle_count() const { return cur_pos_.size(); }
    size_t spring_count() const { return springs_.size(); }
    size_t pinned_count() const { return pinned_count_; }
    size_t seam_weld_count() const { return seam_weld_count_; }

    const std::vector<osaka::render::Vec3>& positions() const { return cur_pos_; }
    const std::vector<osaka::render::Vec3>& normals() const { return cur_normal_; }

    // Returns true if every particle position and normal is finite and bounded.
    bool is_numerically_stable(float max_abs_coord = 1e5f) const;

private:
    ClothParams params_{};
    std::vector<osaka::hg::HgVertex> rest_verts_;
    std::vector<osaka::render::Vec3> cur_pos_;
    std::vector<osaka::render::Vec3> prev_pos_;
    std::vector<osaka::render::Vec3> cur_normal_;
    // Per-vertex dynamic weight in [0, 1]: 0 = pinned to skinning, >0 = free/blended cloth.
    std::vector<float> dynamic_weights_;
    std::vector<ClothSpring> springs_;
    int32_t dynamics_bone_index_ = -1;
    size_t pinned_count_ = 0;
    size_t seam_weld_count_ = 0;
};

} // namespace osaka::engine
