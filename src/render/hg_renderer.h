#pragma once

// Hg Scene Animation Evaluator and OpenGL 3.3 Core Renderer.
// Separates CPU scene/skeleton evaluation (HgSceneState, testable headless) from
// GPU resource management and draw submission (HgGpuScene / HgRenderer).

#include "assets/bin_archive.h"
#include "hg/hg_types.h"
#include "render/gl_loader.h"
#include "render/hg_shaders.h"
#include "render/math3d.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace osaka::render {

enum class LightMode : int {
    Directional = 0, // A1D1 / A1D
    Point = 1,       // A1P1
};

struct LightParams {
    LightMode mode = LightMode::Directional;
    Vec3 direction = {0.4f, 0.7f, -0.6f}; // Direction toward directional light
    Vec3 position = {120.0f, 220.0f, -180.0f};
    Vec3 ambient = {0.45f, 0.45f, 0.48f};
    Vec3 diffuse = {0.75f, 0.74f, 0.72f};
};

// CPU-side scene graph, skeleton, animation evaluation, and bone palette computation.
class HgSceneState {
public:
    struct RuntimeNode {
        std::string name;
        uint32_t node_type = 0;
        int parent_index = -1;
        int mesh_index = -1;
        bool is_joint = false;

        bool rest_visible = true;
        float rest_t[3] = {0.0f, 0.0f, 0.0f};
        float rest_r[3] = {0.0f, 0.0f, 0.0f};
        float rest_s[3] = {1.0f, 1.0f, 1.0f};

        bool cur_visible = true;
        float cur_t[3] = {0.0f, 0.0f, 0.0f};
        float cur_r[3] = {0.0f, 0.0f, 0.0f};
        float cur_s[3] = {1.0f, 1.0f, 1.0f};
        Quat cur_q{};
        bool use_cur_quat = false;

        Mat4 inv_bind = mat4_identity();
        Mat4 world = mat4_identity();
        bool effective_visible = true;
    };

    struct PoseSnapshot {
        struct NodePose {
            float t[3] = {0.0f, 0.0f, 0.0f};
            Quat q{};
            float s[3] = {1.0f, 1.0f, 1.0f};
        };
        std::vector<NodePose> nodes;
    };

    void init_from_file(osaka::hg::HgFile file);

    // Resets all nodes back to bind/rest pose TRS and visibility.
    void reset_to_rest_pose();

    // Captures current local TRS/rotation of every node for smooth animation cross-fading.
    PoseSnapshot capture_pose() const;

    // Cross-fades current local transforms from `from` (alpha=0) to current pose (alpha=1).
    void blend_from_pose(const PoseSnapshot& from, float alpha);

    // Evaluates an .hga animation clip at frame `time` onto matching Transform/Joint nodes.
    // Returns the number of channels applied.
    size_t apply_animation(const osaka::hg::HgFile& anim_file, float time, bool loop = true);

    // Recomputes hierarchical world matrices (`Local * Parent`) and visibility flags.
    void update_world_matrices(const Mat4& root_transform = mat4_identity());

    // Builds bone palette (`InvBind * World`) for a skinned material.
    void compute_bone_palette(const osaka::hg::HgMaterial& mat,
                              std::vector<Mat4>& out_palette) const;

    const osaka::hg::HgFile& file() const { return file_; }
    const std::vector<RuntimeNode>& nodes() const { return nodes_; }
    int find_node(std::string_view name) const;
    int find_geometry(std::string_view name) const;
    int find_material(std::string_view name) const;
    int find_texture(std::string_view name) const;

    // Optional per-node visibility override (e.g. toggling sky domes or accessories).
    void set_node_visible_override(std::string_view name, bool visible);
    void clear_visible_overrides();

    // Sets a node's rest scale (persists across reset_to_rest_pose, e.g. osakaRoot = 16.66f at VA 0x0042E5B7).
    void set_node_rest_scale(std::string_view name, float sx, float sy, float sz);

    // Sets a node's current TRS directly (e.g. maruKage tracking koshi, UI placement, MoneyDial rotation).
    void set_node_current_translation(std::string_view name, float tx, float ty, float tz);
    void set_node_current_rotation(std::string_view name, float rx, float ry, float rz);
    void set_node_current_scale(std::string_view name, float sx, float sy, float sz);

    // Returns the world-space translation/matrix of a node (or zero/identity if not found).
    Vec3 node_world_position(std::string_view name) const;
    Mat4 node_world_matrix(std::string_view name) const;
    Vec3 node_rest_translation(std::string_view name) const;

private:
    osaka::hg::HgFile file_;
    std::vector<RuntimeNode> nodes_;
    std::unordered_map<std::string, int> node_by_name_;
    std::unordered_map<std::string, int> geom_by_name_;
    std::unordered_map<std::string, int> mat_by_name_;
    std::unordered_map<std::string, int> tex_by_name_;
    std::unordered_map<std::string, bool> vis_overrides_;
};

// OpenGL 3.3 Core texture cache backed by read-only texture00..04.bin archives.
class TextureCache {
public:
    struct GpuTexture {
        GLuint id = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        bool has_alpha = false;
    };

    bool init(const osaka::gl::Functions& gl,
              const std::vector<osaka::assets::BinArchive>* texture_archives);
    void destroy();
    void reset_handles();

    // Resolves a texture filename/key (case-insensitive via BinArchive::normalize_key).
    // Falls back to the 1x1 white texture when missing or "__NOTEX__".
    GpuTexture get_or_load(const osaka::gl::Functions& gl, std::string_view filename_or_key);
    // Uploads or replaces an in-memory RGBA texture under a logical key (e.g. "config_en").
    GpuTexture register_rgba(const osaka::gl::Functions& gl,
                             std::string_view key_name,
                             uint32_t width,
                             uint32_t height,
                             const uint8_t* rgba,
                             bool has_alpha);
    GpuTexture white_texture() const { return white_tex_; }

private:
    const std::vector<osaka::assets::BinArchive>* archives_ = nullptr;
    GpuTexture white_tex_{};
    std::unordered_map<std::string, GpuTexture> cache_;
};

// GPU geometry buffers + per-material texture overrides for one loaded HgSceneState.
class HgGpuModel {
public:
    struct GpuGeometry {
        GLuint vao = 0;
        GLuint vbo = 0;
        GLuint ebo = 0;
        GLsizei index_count = 0;
        uint8_t weight_count = 0;
        bool has_color = false;
        bool double_sided = false;
    };

    bool upload(const osaka::gl::Functions& gl, const HgSceneState& state);
    void destroy(const osaka::gl::Functions& gl);
    void reset_gpu_handles();

    // Override texture filename for a logical texture name (e.g. "osaka_skinBody" -> "osaka_skinAzmanga.tga")
    // or directly by material name (e.g. "lambert10" -> "tv_item01_kotatsu.tga" in TSU_HANTV).
    void set_texture_override(std::string_view logical_tex_name, std::string_view tga_filename);
    void set_material_texture_override(std::string_view material_name, std::string_view tga_filename);
    void clear_texture_overrides();

    const std::vector<GpuGeometry>& geometries() const { return geometries_; }
    std::string resolve_texture_filename(const HgSceneState& state,
                                         std::string_view logical_tex_name,
                                         std::string_view material_name = {}) const;

private:
    std::vector<GpuGeometry> geometries_;
    std::unordered_map<std::string, std::string> tex_overrides_;
    std::unordered_map<std::string, std::string> mat_tex_overrides_;
};

class HgRenderer {
public:
    bool init(const osaka::gl::Functions& gl,
              const std::vector<osaka::assets::BinArchive>* texture_archives,
              std::string* error_out = nullptr);
    void destroy(const osaka::gl::Functions& gl);
    void reset_gpu_handles();

    void draw_scene(const osaka::gl::Functions& gl,
                    const HgSceneState& state,
                    const HgGpuModel& gpu_model,
                    const Mat4& view_proj,
                    const LightParams& light,
                    bool wireframe = false,
                    const HgSceneState* skeleton_override = nullptr,
                    bool force_double_sided = false);

    // Uploads an in-memory RGBA texture into the renderer's texture cache.
    void register_rgba_texture(const osaka::gl::Functions& gl,
                               std::string_view key_name,
                               uint32_t width,
                               uint32_t height,
                               const uint8_t* rgba,
                               bool has_alpha);

private:
    HgShaderProgram shader_;
    TextureCache textures_;
};

} // namespace osaka::render
