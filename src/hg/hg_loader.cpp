#include "hg/hg_loader.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

namespace osaka::hg {

namespace {

// Exact 19-entry table from g_HgVertexBitStrides (VA 0x004E6524..0x004E656F).
constexpr std::array<uint32_t, 19> kVertexBitStrides = {
    12, 12, 12, 12, // bits 0..3
    16, 16,         // bits 4..5
    4,  4,  4,  4,  // bits 6..9
    16,             // bit 10
    8,  8,  8,  8,  // bits 11..14
    8,  8,  8,  8,  // bits 15..18
};

struct ByteReader {
    std::span<const uint8_t> buf;
    size_t pos = 0;

    size_t remaining() const { return pos <= buf.size() ? (buf.size() - pos) : 0; }

    bool read_u16(uint16_t& out) {
        if (remaining() < 2) {
            return false;
        }
        out = static_cast<uint16_t>(buf[pos]) | static_cast<uint16_t>(buf[pos + 1] << 8);
        pos += 2;
        return true;
    }

    bool read_u32(uint32_t& out) {
        if (remaining() < 4) {
            return false;
        }
        out = static_cast<uint32_t>(buf[pos]) |
              (static_cast<uint32_t>(buf[pos + 1]) << 8) |
              (static_cast<uint32_t>(buf[pos + 2]) << 16) |
              (static_cast<uint32_t>(buf[pos + 3]) << 24);
        pos += 4;
        return true;
    }

    bool read_i32(int32_t& out) {
        uint32_t u = 0;
        if (!read_u32(u)) {
            return false;
        }
        out = static_cast<int32_t>(u);
        return true;
    }

    bool read_f32(float& out) {
        uint32_t bits = 0;
        if (!read_u32(bits)) {
            return false;
        }
        std::memcpy(&out, &bits, sizeof(float));
        return true;
    }

    // Replicates Hg_ReadPackedFields 's' (VA 0x00475180):
    // NUL-terminated ASCII string padded to ((strlen / 4) * 4) + 4 bytes.
    bool read_padded_string(std::string& out) {
        size_t end = pos;
        while (end < buf.size() && buf[end] != 0) {
            ++end;
        }
        if (end >= buf.size()) {
            return false;
        }
        const size_t len = end - pos;
        const size_t padded_len = ((len / 4u) * 4u) + 4u;
        if (remaining() < padded_len) {
            return false;
        }
        out.assign(reinterpret_cast<const char*>(buf.data() + pos), len);
        pos += padded_len;
        return true;
    }

    bool skip(size_t n) {
        if (remaining() < n) {
            return false;
        }
        pos += n;
        return true;
    }
};

bool decode_vertex(std::span<const uint8_t> raw, uint32_t fvf_mask, HgVertex& out) {
    ByteReader r{raw, 0};
    out = HgVertex{};

    for (uint32_t bit = 0; bit < kVertexBitStrides.size(); ++bit) {
        if (((fvf_mask >> bit) & 1u) == 0u) {
            continue;
        }
        switch (bit) {
        case 0:
            if (!r.read_f32(out.pos[0]) || !r.read_f32(out.pos[1]) || !r.read_f32(out.pos[2])) {
                return false;
            }
            break;
        case 1:
            if (!r.read_f32(out.normal[0]) || !r.read_f32(out.normal[1]) ||
                !r.read_f32(out.normal[2])) {
                return false;
            }
            break;
        case 4:
            if (!r.read_f32(out.color[0]) || !r.read_f32(out.color[1]) ||
                !r.read_f32(out.color[2]) || !r.read_f32(out.color[3])) {
                return false;
            }
            out.has_color = true;
            break;
        case 6:
        case 7:
        case 8:
        case 9: {
            const uint32_t widx = bit - 6u;
            if (!r.read_f32(out.weights[widx])) {
                return false;
            }
            out.weight_count = static_cast<uint8_t>(std::max<uint32_t>(out.weight_count, widx + 1u));
            break;
        }
        case 10:
            for (int k = 0; k < 4; ++k) {
                if (!r.read_f32(out.bone_reg_indices[k])) {
                    return false;
                }
                const float idx_f = std::round(out.bone_reg_indices[k] / 3.0f);
                const int idx_i = static_cast<int>(idx_f);
                out.bone_indices[k] = static_cast<uint8_t>(std::clamp(idx_i, 0, 255));
            }
            break;
        case 11:
            if (!r.read_f32(out.uv[0]) || !r.read_f32(out.uv[1])) {
                return false;
            }
            out.has_uv = true;
            break;
        default:
            if (!r.skip(kVertexBitStrides[bit])) {
                return false;
            }
            break;
        }
    }
    return r.remaining() == 0;
}

bool read_transform_body(ByteReader& r, HgTransform& out) {
    if (!r.read_padded_string(out.name) || !r.read_u32(out.visible)) {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        if (!r.read_f32(out.translate[i])) {
            return false;
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (!r.read_f32(out.rotate[i])) {
            return false;
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (!r.read_f32(out.scale[i])) {
            return false;
        }
    }
    return true;
}

// Chunk 0: Hg_Chunk_ReadGeometry (VA 0x0045EEF0)
bool parse_chunk_geometry(ByteReader& r, HgFile& out, std::string& err) {
    HgGeometry geom;
    uint32_t double_sided = 0;
    uint32_t skip_flag = 0;

    if (!r.read_padded_string(geom.name) || !r.read_f32(geom.bound_radius) ||
        !r.read_f32(geom.bound_center[0]) || !r.read_f32(geom.bound_center[1]) ||
        !r.read_f32(geom.bound_center[2]) || !r.read_u32(double_sided) ||
        !r.read_u32(geom.fvf_mask) || !r.read_u32(skip_flag)) {
        err = "Truncated Chunk 0 (Geometry) header";
        return false;
    }

    geom.double_sided = (double_sided != 0);
    geom.vertex_stride = calc_vertex_stride(geom.fvf_mask);

    if (skip_flag != 0) {
        out.geometries.push_back(std::move(geom));
        return true;
    }

    uint32_t vertex_count = 0;
    if (!r.read_u32(vertex_count)) {
        err = "Truncated Chunk 0 vertex_count";
        return false;
    }

    const uint64_t vertex_bytes =
        static_cast<uint64_t>(vertex_count) * static_cast<uint64_t>(geom.vertex_stride);
    if (geom.vertex_stride == 0 || r.remaining() < vertex_bytes) {
        err = "Invalid or truncated Chunk 0 vertex buffer for '" + geom.name + "'";
        return false;
    }

    geom.vertices.resize(vertex_count);
    for (uint32_t i = 0; i < vertex_count; ++i) {
        const auto vslice = r.buf.subspan(r.pos, geom.vertex_stride);
        if (!decode_vertex(vslice, geom.fvf_mask, geom.vertices[i])) {
            err = "Failed to decode vertex in '" + geom.name + "'";
            return false;
        }
        r.pos += geom.vertex_stride;
    }

    uint32_t prim_count = 0;
    if (!r.read_u32(prim_count)) {
        err = "Truncated Chunk 0 prim_count";
        return false;
    }

    geom.primitives.resize(prim_count);
    for (uint32_t p = 0; p < prim_count; ++p) {
        uint32_t index_count = 0;
        if (!r.read_u32(geom.primitives[p].prim_type) || !r.read_u32(index_count)) {
            err = "Truncated Chunk 0 primitive header";
            return false;
        }
        if (r.remaining() < static_cast<uint64_t>(index_count) * 2u) {
            err = "Truncated Chunk 0 index buffer";
            return false;
        }
        geom.primitives[p].indices.resize(index_count);
        for (uint32_t k = 0; k < index_count; ++k) {
            if (!r.read_u16(geom.primitives[p].indices[k])) {
                err = "Truncated Chunk 0 index element";
                return false;
            }
        }
    }

    out.geometries.push_back(std::move(geom));
    return true;
}

// Chunk 1: Hg_Chunk_ReadMaterial (VA 0x0045F080)
bool parse_chunk_material(ByteReader& r, HgFile& out, std::string& err) {
    HgMaterial mat;
    if (!r.read_padded_string(mat.name) || !r.read_u32(mat.shader_type)) {
        err = "Truncated Chunk 1 (Material) header";
        return false;
    }
    if (mat.shader_type > 8u) {
        err = "Unknown Material shader_type=" + std::to_string(mat.shader_type);
        return false;
    }
    if (!r.read_padded_string(mat.texture_name)) {
        err = "Truncated Chunk 1 texture_name";
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        if (!r.read_f32(mat.color0[i])) {
            err = "Truncated Chunk 1 color0";
            return false;
        }
    }
    if (mat.shader_type != 0u) {
        for (int i = 0; i < 4; ++i) {
            if (!r.read_f32(mat.color1[i])) {
                err = "Truncated Chunk 1 color1";
                return false;
            }
        }
    }

    const bool has_bones = (mat.shader_type >= 2u && mat.shader_type <= 4u) ||
                           (mat.shader_type >= 6u && mat.shader_type <= 8u);
    const bool has_springs = (mat.shader_type >= 6u && mat.shader_type <= 8u);

    if (has_bones) {
        uint32_t bone_count = 0;
        if (!r.read_u32(bone_count)) {
            err = "Truncated Chunk 1 bone_count";
            return false;
        }
        mat.bone_names.resize(bone_count);
        for (uint32_t i = 0; i < bone_count; ++i) {
            if (!r.read_padded_string(mat.bone_names[i])) {
                err = "Truncated Chunk 1 bone_name";
                return false;
            }
            if (has_springs && mat.bone_names[i].rfind("DynamicsBone", 0) == 0) {
                mat.dynamics_bone_index = static_cast<int32_t>(i);
            }
        }
    }

    if (has_springs) {
        uint32_t spring_bytes = 0;
        if (!r.read_u32(spring_bytes) || (spring_bytes % 4u) != 0u || r.remaining() < spring_bytes) {
            err = "Invalid or truncated Chunk 1 cloth spring table";
            return false;
        }
        const uint32_t word_count = spring_bytes / 4u;
        int32_t current_vertex = 0;
        for (uint32_t i = 0; i < word_count; ++i) {
            int32_t val = 0;
            if (!r.read_i32(val)) {
                err = "Truncated Chunk 1 spring entry";
                return false;
            }
            if (val == -1) {
                ++current_vertex;
            } else {
                mat.springs.push_back(HgSpringConstraint{current_vertex, val, 1.0f});
            }
        }
    }

    out.materials.push_back(std::move(mat));
    return true;
}

// Chunk 2: Hg_Chunk_ReadMesh (VA 0x00460EF0)
bool parse_chunk_mesh(ByteReader& r, HgFile& out, std::string& err) {
    HgMesh mesh;
    uint32_t count = 0;
    if (!r.read_padded_string(mesh.name) || !r.read_u32(count)) {
        err = "Truncated Chunk 2 (Mesh) header";
        return false;
    }
    mesh.submeshes.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        if (!r.read_padded_string(mesh.submeshes[i].material_name) ||
            !r.read_padded_string(mesh.submeshes[i].geometry_name)) {
            err = "Truncated Chunk 2 submesh entry";
            return false;
        }
    }
    out.meshes.push_back(std::move(mesh));
    return true;
}

// Chunk 3: Hg_Chunk_ReadTexture (VA 0x00460E00)
bool parse_chunk_texture(ByteReader& r, HgFile& out, std::string& err) {
    HgTexture tex;
    if (!r.read_padded_string(tex.name) || !r.read_padded_string(tex.filename)) {
        err = "Truncated Chunk 3 (Texture) strings";
        return false;
    }
    for (size_t i = 0; i < 5; ++i) {
        if (!r.read_u32(tex.params[i])) {
            err = "Truncated Chunk 3 texture params";
            return false;
        }
    }
    // SCREENSAVER.hgm uses a legacy 5-word Texture chunk (omitting the 6th float alpha_flag).
    if (r.remaining() == 4u) {
        if (!r.read_f32(tex.alpha_flag)) {
            err = "Truncated Chunk 3 alpha_flag";
            return false;
        }
    } else if (r.remaining() == 0u) {
        tex.alpha_flag = 0.0f;
        tex.is_legacy_5word = true;
    } else {
        err = "Unexpected Chunk 3 trailing byte count: " + std::to_string(r.remaining());
        return false;
    }
    out.textures.push_back(std::move(tex));
    return true;
}

// Chunk 4: Hg_Chunk_ReadTransform (VA 0x004617F0)
bool parse_chunk_transform(ByteReader& r, HgFile& out, std::string& err) {
    HgTransform tr;
    if (!read_transform_body(r, tr)) {
        err = "Truncated Chunk 4 (Transform)";
        return false;
    }
    out.transforms.push_back(std::move(tr));
    return true;
}

// Chunk 7: Hg_Chunk_ReadAnimChannel (VA 0x00461290)
bool parse_chunk_anim_channel(ByteReader& r, HgFile& out, std::string& err) {
    HgAnimChannel ch;
    if (!r.read_padded_string(ch.name) || !r.read_padded_string(ch.curve_name) ||
        !r.read_padded_string(ch.target_name) || !r.read_u32(ch.target_type) ||
        !r.read_u32(ch.property_id)) {
        err = "Truncated Chunk 7 (AnimChannel)";
        return false;
    }
    out.anim_channels.push_back(std::move(ch));
    return true;
}

// Chunk 8: Hg_Chunk_ReadAnimCurve (VA 0x00461190)
bool parse_chunk_anim_curve(ByteReader& r, HgFile& out, std::string& err) {
    HgAnimCurve curve;
    uint32_t skip_flag = 0;
    if (!r.read_padded_string(curve.name) || !r.read_u32(skip_flag)) {
        err = "Truncated Chunk 8 (AnimCurve) header";
        return false;
    }
    if (skip_flag == 0u) {
        uint32_t seg_count = 0;
        if (!r.read_u32(seg_count)) {
            err = "Truncated Chunk 8 segment_count";
            return false;
        }
        curve.segments.reserve(seg_count);
        float accum_time = 0.0f;
        for (uint32_t i = 0; i < seg_count; ++i) {
            HgAnimSegment seg;
            seg.start_time = accum_time;
            if (!r.read_f32(seg.duration) || !r.read_f32(seg.delta) ||
                !r.read_f32(seg.start_value)) {
                err = "Truncated Chunk 8 segment data";
                return false;
            }
            accum_time += seg.duration;
            curve.segments.push_back(seg);
        }
    }
    out.anim_curves.push_back(std::move(curve));
    return true;
}

// Chunk 9: Hg_Chunk_ReadAnimClip (VA 0x00461490)
bool parse_chunk_anim_clip(ByteReader& r, HgFile& out, std::string& err) {
    HgAnimClip clip;
    uint32_t count = 0;
    if (!r.read_padded_string(clip.name) || !r.read_u32(count)) {
        err = "Truncated Chunk 9 (AnimClip) header";
        return false;
    }
    clip.channel_names.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        if (!r.read_padded_string(clip.channel_names[i])) {
            err = "Truncated Chunk 9 channel_name";
            return false;
        }
    }
    out.anim_clips.push_back(std::move(clip));
    return true;
}

// Chunk 10: Hg_Chunk_ReadSceneGraph (VA 0x00461630)
bool parse_scene_node_recursive(ByteReader& r, HgSceneNode& node, int depth, std::string& err) {
    if (depth > 256) {
        err = "Chunk 10 (SceneGraph) recursion depth exceeded";
        return false;
    }
    uint32_t child_count = 0;
    if (!r.read_padded_string(node.name) || !r.read_u32(node.node_type) ||
        !r.read_u32(child_count)) {
        err = "Truncated Chunk 10 (SceneGraph) node";
        return false;
    }
    node.children.resize(child_count);
    for (uint32_t i = 0; i < child_count; ++i) {
        if (!parse_scene_node_recursive(r, node.children[i], depth + 1, err)) {
            return false;
        }
    }
    return true;
}

// Chunk 11: Hg_Chunk_ReadJoint (VA 0x00461930)
bool parse_chunk_joint(ByteReader& r, HgFile& out, std::string& err) {
    HgJoint joint;
    if (!read_transform_body(r, joint.transform)) {
        err = "Truncated Chunk 11 (Joint) transform header";
        return false;
    }
    // 3 columns x 4 rows stored sequentially, 4th column = (0, 0, 0, 1).
    for (int col = 0; col < 3; ++col) {
        for (int row = 0; row < 4; ++row) {
            if (!r.read_f32(joint.inv_bind_matrix[static_cast<size_t>(row * 4 + col)])) {
                err = "Truncated Chunk 11 inv_bind_matrix";
                return false;
            }
        }
    }
    joint.inv_bind_matrix[3] = 0.0f;
    joint.inv_bind_matrix[7] = 0.0f;
    joint.inv_bind_matrix[11] = 0.0f;
    joint.inv_bind_matrix[15] = 1.0f;

    out.joints.push_back(std::move(joint));
    return true;
}

bool is_finite_arr(const float* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(p[i])) {
            return false;
        }
    }
    return true;
}

} // namespace

std::vector<uint32_t> HgPrimitive::expand_triangles() const {
    std::vector<uint32_t> tris;
    if (indices.size() < 3) {
        return tris;
    }
    if (prim_type == 1u) {
        // Stitched D3DPT_TRIANGLESTRIP
        tris.reserve((indices.size() - 2u) * 3u);
        for (size_t i = 0; i + 2 < indices.size(); ++i) {
            const uint32_t i0 = indices[i];
            const uint32_t i1 = indices[i + 1];
            const uint32_t i2 = indices[i + 2];
            if (i0 == i1 || i1 == i2 || i0 == i2) {
                continue; // skip degenerate stitch triangle
            }
            if ((i & 1u) == 0u) {
                tris.push_back(i0);
                tris.push_back(i1);
                tris.push_back(i2);
            } else {
                tris.push_back(i0);
                tris.push_back(i2);
                tris.push_back(i1);
            }
        }
    } else {
        // Fallback: triangle list
        const size_t n = (indices.size() / 3u) * 3u;
        tris.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            tris.push_back(indices[i]);
        }
    }
    return tris;
}

float HgAnimCurve::total_duration() const {
    if (segments.empty()) {
        return 0.0f;
    }
    const auto& last = segments.back();
    return last.start_time + last.duration;
}

float HgAnimCurve::evaluate(float time) const {
    // Matches Hg_AnimCurve_Sample (VA 0x0045D090): binary search for the last segment
    // with start_time <= time, then linear interpolation clamped to [0, total_duration].
    if (segments.empty()) {
        return 0.0f;
    }
    if (time <= segments.front().start_time) {
        return segments.front().start_value;
    }

    size_t lo = 0;
    size_t hi = segments.size() - 1u;
    while (hi - lo >= 2u) {
        const size_t mid = lo + (hi - lo) / 2u;
        if (segments[mid].start_time < time) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    const size_t idx = (segments[hi].start_time <= time) ? hi : lo;
    const auto& seg = segments[idx];
    const float end_t = seg.start_time + seg.duration;
    if (time >= end_t) {
        return seg.start_value + seg.delta;
    }
    if (seg.duration <= 0.0f) {
        return seg.start_value;
    }
    const float u = (time - seg.start_time) / seg.duration;
    return seg.start_value + seg.delta * u;
}

uint32_t calc_vertex_stride(uint32_t fvf_mask) {
    uint32_t stride = 0;
    for (uint32_t bit = 0; bit < kVertexBitStrides.size(); ++bit) {
        if (((fvf_mask >> bit) & 1u) != 0u) {
            stride += kVertexBitStrides[bit];
        }
    }
    return stride;
}

bool parse_hg_stream(std::span<const uint8_t> bytes,
                     HgFile& out_file,
                     uint32_t chunk_mask,
                     std::string* error_out) {
    out_file = HgFile{};
    if (bytes.empty()) {
        if (error_out) {
            *error_out = "Empty Hg chunk stream";
        }
        return false;
    }

    size_t offset = 0;
    while (offset < bytes.size()) {
        if (bytes.size() - offset < 8u) {
            if (error_out) {
                *error_out = "Truncated chunk header at byte " + std::to_string(offset);
            }
            return false;
        }

        ByteReader hdr{bytes.subspan(offset, 8u), 0};
        uint32_t chunk_type = 0;
        uint32_t chunk_size = 0;
        hdr.read_u32(chunk_type);
        hdr.read_u32(chunk_size);

        if (chunk_size < 8u || static_cast<uint64_t>(offset) + chunk_size > bytes.size()) {
            if (error_out) {
                std::ostringstream oss;
                oss << "Invalid chunk size=" << chunk_size << " (type=" << chunk_type
                    << ") at offset " << offset << " / " << bytes.size();
                *error_out = oss.str();
            }
            return false;
        }

        ++out_file.total_chunks;
        const bool enabled = (chunk_mask & (1u << (chunk_type & 31u))) != 0u;
        if (enabled) {
            ByteReader payload{bytes.subspan(offset + 8u, chunk_size - 8u), 0};
            std::string local_err;
            bool ok = false;

            switch (chunk_type) {
            case 0:
                ok = parse_chunk_geometry(payload, out_file, local_err);
                break;
            case 1:
                ok = parse_chunk_material(payload, out_file, local_err);
                break;
            case 2:
                ok = parse_chunk_mesh(payload, out_file, local_err);
                break;
            case 3:
                ok = parse_chunk_texture(payload, out_file, local_err);
                break;
            case 4:
                ok = parse_chunk_transform(payload, out_file, local_err);
                break;
            case 7:
                ok = parse_chunk_anim_channel(payload, out_file, local_err);
                break;
            case 8:
                ok = parse_chunk_anim_curve(payload, out_file, local_err);
                break;
            case 9:
                ok = parse_chunk_anim_clip(payload, out_file, local_err);
                break;
            case 10: {
                HgSceneNode root;
                ok = parse_scene_node_recursive(payload, root, 0, local_err);
                if (ok) {
                    out_file.scene_roots.push_back(std::move(root));
                }
                break;
            }
            case 11:
                ok = parse_chunk_joint(payload, out_file, local_err);
                break;
            default:
                local_err = "Unsupported chunk type " + std::to_string(chunk_type);
                ok = false;
                break;
            }

            if (!ok) {
                if (error_out) {
                    *error_out = local_err + " (chunk offset " + std::to_string(offset) + ")";
                }
                return false;
            }
            if (payload.remaining() != 0u) {
                if (error_out) {
                    std::ostringstream oss;
                    oss << "Chunk type=" << chunk_type << " at offset " << offset << " left "
                        << payload.remaining() << " unconsumed byte(s)";
                    *error_out = oss.str();
                }
                return false;
            }
        }

        offset += chunk_size;
    }

    return true;
}

bool validate_hg_file(const HgFile& file, std::string* error_out) {
    auto fail = [&](const std::string& msg) {
        if (error_out) {
            *error_out = msg;
        }
        return false;
    };

    for (const auto& g : file.geometries) {
        if (!std::isfinite(g.bound_radius) || !is_finite_arr(g.bound_center, 3)) {
            return fail("Non-finite bounding sphere in geometry '" + g.name + "'");
        }
        for (size_t vi = 0; vi < g.vertices.size(); ++vi) {
            const auto& v = g.vertices[vi];
            if (!is_finite_arr(v.pos, 3) || !is_finite_arr(v.normal, 3) ||
                !is_finite_arr(v.color, 4) || !is_finite_arr(v.uv, 2) ||
                !is_finite_arr(v.weights, 4) || !is_finite_arr(v.bone_reg_indices, 4)) {
                return fail("Non-finite vertex attribute in geometry '" + g.name + "' at v=" +
                            std::to_string(vi));
            }
        }
        for (const auto& p : g.primitives) {
            for (uint16_t idx : p.indices) {
                if (idx >= g.vertices.size()) {
                    return fail("Vertex index out of range in geometry '" + g.name + "'");
                }
            }
        }
    }

    for (const auto& m : file.materials) {
        if (!is_finite_arr(m.color0, 4) || !is_finite_arr(m.color1, 4)) {
            return fail("Non-finite color in material '" + m.name + "'");
        }
    }

    for (const auto& t : file.textures) {
        if (!std::isfinite(t.alpha_flag)) {
            return fail("Non-finite alpha_flag in texture '" + t.name + "'");
        }
    }

    for (const auto& tr : file.transforms) {
        if (!is_finite_arr(tr.translate, 3) || !is_finite_arr(tr.rotate, 3) ||
            !is_finite_arr(tr.scale, 3)) {
            return fail("Non-finite TRS in transform '" + tr.name + "'");
        }
    }

    for (const auto& j : file.joints) {
        if (!is_finite_arr(j.transform.translate, 3) || !is_finite_arr(j.transform.rotate, 3) ||
            !is_finite_arr(j.transform.scale, 3) || !is_finite_arr(j.inv_bind_matrix.data(), 16)) {
            return fail("Non-finite matrix/TRS in joint '" + j.transform.name + "'");
        }
    }

    for (const auto& c : file.anim_curves) {
        for (const auto& s : c.segments) {
            if (!std::isfinite(s.start_time) || !std::isfinite(s.duration) ||
                !std::isfinite(s.delta) || !std::isfinite(s.start_value)) {
                return fail("Non-finite animation curve segment in '" + c.name + "'");
            }
        }
    }

    return true;
}

} // namespace osaka::hg
