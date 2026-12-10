#pragma once

// Core data structures for Osaka Simulator's proprietary Hg engine assets (.hgm / .hga).
// Reversed from Hg_ParseChunkStream (VA 0x0045EDE0) and its 10 chunk handlers.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace osaka::hg {

enum class ChunkType : uint32_t {
    Geometry = 0,     // Hg_Chunk_ReadGeometry    (VA 0x0045EEF0)
    Material = 1,     // Hg_Chunk_ReadMaterial    (VA 0x0045F080)
    Mesh = 2,         // Hg_Chunk_ReadMesh        (VA 0x00460EF0)
    Texture = 3,      // Hg_Chunk_ReadTexture     (VA 0x00460E00)
    Transform = 4,    // Hg_Chunk_ReadTransform   (VA 0x004617F0)
    AnimChannel = 7,  // Hg_Chunk_ReadAnimChannel (VA 0x00461290)
    AnimCurve = 8,    // Hg_Chunk_ReadAnimCurve   (VA 0x00461190)
    AnimClip = 9,     // Hg_Chunk_ReadAnimClip    (VA 0x00461490)
    SceneGraph = 10,  // Hg_Chunk_ReadSceneGraph  (VA 0x00461630)
    Joint = 11,       // Hg_Chunk_ReadJoint       (VA 0x00461930)
};

// Vertex attribute bitmask flags (g_HgVertexBitStrides, VA 0x004E6524).
constexpr uint32_t kFvfPosition = 1u << 0;
constexpr uint32_t kFvfNormal = 1u << 1;
constexpr uint32_t kFvfColor = 1u << 4;
constexpr uint32_t kFvfWeight0 = 1u << 6;
constexpr uint32_t kFvfWeight1 = 1u << 7;
constexpr uint32_t kFvfWeight2 = 1u << 8;
constexpr uint32_t kFvfWeight3 = 1u << 9;
constexpr uint32_t kFvfBoneIndices = 1u << 10;
constexpr uint32_t kFvfTexCoord0 = 1u << 11;

struct HgVertex {
    float pos[3] = {0.0f, 0.0f, 0.0f};
    float normal[3] = {0.0f, 1.0f, 0.0f};
    float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float uv[2] = {0.0f, 0.0f};
    float weights[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    // Stored as raw register offsets (bone_idx * 3.0f) in .hgm; decoded bone index is round(reg / 3.0f).
    float bone_reg_indices[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    uint8_t bone_indices[4] = {0, 0, 0, 0};
    uint8_t weight_count = 0;
    bool has_color = false;
    bool has_uv = false;
};

struct HgPrimitive {
    uint32_t prim_type = 1; // 1 = D3DPT_TRIANGLESTRIP (stitched with degenerate triangles)
    std::vector<uint16_t> indices;

    // Expands stitched triangle strip into triangle list (3 indices per non-degenerate triangle).
    std::vector<uint32_t> expand_triangles() const;
};

struct HgGeometry {
    std::string name;
    float bound_radius = 0.0f;
    float bound_center[3] = {0.0f, 0.0f, 0.0f};
    bool double_sided = false;
    uint32_t fvf_mask = 0;
    uint32_t vertex_stride = 0;
    std::vector<HgVertex> vertices;
    std::vector<HgPrimitive> primitives;
};

struct HgSpringConstraint {
    int32_t vertex_a = 0;
    int32_t vertex_b = 0;
    float rest_weight = 1.0f;
};

struct HgMaterial {
    std::string name;
    uint32_t shader_type = 0; // 0=Constant, 1=Lambert, 2..4=2WS..4WS, 5=VC, 6..8=Dynamics
    std::string texture_name; // "__NOTEX__" normalized as stored; original maps to "dummyTex"
    float color0[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float color1[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    std::vector<std::string> bone_names;
    int32_t dynamics_bone_index = -1;
    std::vector<HgSpringConstraint> springs;
};

struct HgSubMesh {
    std::string material_name;
    std::string geometry_name;
};

struct HgMesh {
    std::string name;
    std::vector<HgSubMesh> submeshes;
};

struct HgTexture {
    std::string name;
    std::string filename;
    std::array<uint32_t, 5> params = {0, 0, 0, 0, 0};
    float alpha_flag = 0.0f;
    bool is_legacy_5word = false;
};

struct HgTransform {
    std::string name;
    uint32_t visible = 1;
    float translate[3] = {0.0f, 0.0f, 0.0f};
    float rotate[3] = {0.0f, 0.0f, 0.0f};
    float scale[3] = {1.0f, 1.0f, 1.0f};
};

struct HgJoint {
    HgTransform transform;
    // 4x4 inverse bind matrix stored in row-major order m[row * 4 + col].
    // Matches Hg_Chunk_ReadJoint (VA 0x00461930): 3 columns x 4 rows + implicit 4th column (0,0,0,1).
    std::array<float, 16> inv_bind_matrix = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
};

struct HgAnimSegment {
    float start_time = 0.0f;
    float duration = 0.0f;
    float delta = 0.0f;
    float start_value = 0.0f;
};

struct HgAnimCurve {
    std::string name;
    std::vector<HgAnimSegment> segments;

    float total_duration() const;
    float evaluate(float time) const;
};

struct HgAnimChannel {
    std::string name;
    std::string curve_name;
    std::string target_name;
    uint32_t target_type = 0; // 4 = Transform, 11 = Joint, 3 = Texture, ...
    uint32_t property_id = 0; // 0..2=T, 3..5=R, 6..8=S, 9=visibility
};

struct HgAnimClip {
    std::string name;
    std::vector<std::string> channel_names;
};

struct HgSceneNode {
    std::string name;
    uint32_t node_type = 0;
    std::vector<HgSceneNode> children;
};

struct HgFile {
    std::vector<HgGeometry> geometries;
    std::vector<HgMaterial> materials;
    std::vector<HgMesh> meshes;
    std::vector<HgTexture> textures;
    std::vector<HgTransform> transforms;
    std::vector<HgJoint> joints;
    std::vector<HgAnimCurve> anim_curves;
    std::vector<HgAnimChannel> anim_channels;
    std::vector<HgAnimClip> anim_clips;
    std::vector<HgSceneNode> scene_roots;
    size_t total_chunks = 0;
};

} // namespace osaka::hg
