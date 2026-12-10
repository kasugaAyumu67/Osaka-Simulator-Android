// tools/hgm_inspect — Inspector and OBJ/glTF 2.0 exporter for Hg .hgm and .hga files.
// Reads either a loose .hgm/.hga file (--file) or directly from a .bin archive (--archive + --entry).

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"
#include "hg/hg_loader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace {

void print_usage(const char* argv0) {
    std::printf(
        "Usage: %s [input] [options]\n"
        "Input (choose one):\n"
        "  --file <path>          Read extracted .hgm or .hga file from disk\n"
        "  --data-dir <dir>       Read-only game directory (default: \"Osaka Simulator FINAL\")\n"
        "  --archive <id>         Archive id/path (e.g. model04, animation00)\n"
        "  --entry <key_or_path>  Asset key/path inside --archive (e.g. OSAKA or model/osaka/osaka.hgm)\n"
        "Options:\n"
        "  --tree                 Print full Chunk 10 scene graph hierarchy\n"
        "  --export-obj <path>    Export geometry to Wavefront .obj (+ .mtl)\n"
        "  --export-gltf <path>   Export scene & meshes to glTF 2.0 (.gltf + .bin)\n"
        "  --help                 Show this help message\n",
        argv0);
}

bool is_path_within(const fs::path& candidate, const fs::path& root) {
    std::error_code ec1;
    std::error_code ec2;
    const fs::path abs_cand = fs::weakly_canonical(candidate, ec1);
    const fs::path abs_root = fs::weakly_canonical(root, ec2);
    if (ec1 || ec2) {
        return false;
    }
    auto it_root = abs_root.begin();
    auto it_cand = abs_cand.begin();
    for (; it_root != abs_root.end(); ++it_root, ++it_cand) {
        if (it_cand == abs_cand.end() || *it_cand != *it_root) {
            return false;
        }
    }
    return true;
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char ch : s) {
        switch (ch) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out.push_back(ch);
            break;
        }
    }
    return out;
}

using Mat4 = std::array<float, 16>; // row-major: m[row * 4 + col]

Mat4 mat4_identity() {
    return {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
}

Mat4 mat4_mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[static_cast<size_t>(row * 4 + k)] * b[static_cast<size_t>(k * 4 + col)];
            }
            r[static_cast<size_t>(row * 4 + col)] = sum;
        }
    }
    return r;
}

std::array<float, 4> euler_xyz_to_quat(float rx, float ry, float rz) {
    const float cx = std::cos(rx * 0.5f);
    const float sx = std::sin(rx * 0.5f);
    const float cy = std::cos(ry * 0.5f);
    const float sy = std::sin(ry * 0.5f);
    const float cz = std::cos(rz * 0.5f);
    const float sz = std::sin(rz * 0.5f);

    // Intrinsic Z*Y*X composition (standard Maya XYZ Euler order: v' = Rz * Ry * Rx * v).
    return {
        sx * cy * cz - cx * sy * sz, // x
        cx * sy * cz + sx * cy * sz, // y
        cx * cy * sz - sx * sy * cz, // z
        cx * cy * cz + sx * sy * sz, // w
    };
}

Mat4 trs_matrix(const osaka::hg::HgTransform& tr) {
    const float cx = std::cos(tr.rotate[0]);
    const float sx = std::sin(tr.rotate[0]);
    const float cy = std::cos(tr.rotate[1]);
    const float sy = std::sin(tr.rotate[1]);
    const float cz = std::cos(tr.rotate[2]);
    const float sz = std::sin(tr.rotate[2]);

    const Mat4 rx = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, cx,   -sx,  0.0f,
        0.0f, sx,   cx,   0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    const Mat4 ry = {
        cy,   0.0f, sy,   0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        -sy,  0.0f, cy,   0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    const Mat4 rz = {
        cz,   -sz,  0.0f, 0.0f,
        sz,   cz,   0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    const Mat4 sc = {
        tr.scale[0], 0.0f,        0.0f,        0.0f,
        0.0f,        tr.scale[1], 0.0f,        0.0f,
        0.0f,        0.0f,        tr.scale[2], 0.0f,
        0.0f,        0.0f,        0.0f,        1.0f,
    };
    Mat4 m = mat4_mul(mat4_mul(rz, ry), mat4_mul(rx, sc));
    m[3] = tr.translate[0];
    m[7] = tr.translate[1];
    m[11] = tr.translate[2];
    return m;
}

std::array<float, 3> transform_point(const Mat4& m, const float p[3]) {
    return {
        m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3],
        m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
        m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11],
    };
}

std::array<float, 3> transform_normal(const Mat4& m, const float n[3]) {
    float x = m[0] * n[0] + m[1] * n[1] + m[2] * n[2];
    float y = m[4] * n[0] + m[5] * n[1] + m[6] * n[2];
    float z = m[8] * n[0] + m[9] * n[1] + m[10] * n[2];
    const float len = std::sqrt(x * x + y * y + z * z);
    if (len > 1e-6f) {
        x /= len;
        y /= len;
        z /= len;
    }
    return {x, y, z};
}

void print_scene_tree(const osaka::hg::HgSceneNode& node, int depth) {
    for (int i = 0; i < depth; ++i) {
        std::printf("  ");
    }
    std::printf("- %s (type=%u, children=%zu)\n",
                node.name.c_str(),
                node.node_type,
                node.children.size());
    for (const auto& child : node.children) {
        print_scene_tree(child, depth + 1);
    }
}

void print_summary(const osaka::hg::HgFile& file, const std::string& label, bool show_tree) {
    size_t total_verts = 0;
    size_t total_tris = 0;
    for (const auto& g : file.geometries) {
        total_verts += g.vertices.size();
        for (const auto& p : g.primitives) {
            total_tris += p.expand_triangles().size() / 3u;
        }
    }

    size_t total_springs = 0;
    for (const auto& m : file.materials) {
        total_springs += m.springs.size();
    }

    float max_anim_duration = 0.0f;
    for (const auto& c : file.anim_curves) {
        max_anim_duration = std::max(max_anim_duration, c.total_duration());
    }

    std::printf("=== %s ===\n", label.c_str());
    std::printf("  Chunks:     %zu\n", file.total_chunks);
    std::printf("  Geometries: %zu (vertices=%zu, triangles=%zu)\n",
                file.geometries.size(),
                total_verts,
                total_tris);
    std::printf("  Materials:  %zu (cloth_springs=%zu)\n", file.materials.size(), total_springs);
    std::printf("  Meshes:     %zu\n", file.meshes.size());
    std::printf("  Textures:   %zu\n", file.textures.size());
    std::printf("  Transforms: %zu\n", file.transforms.size());
    std::printf("  Joints:     %zu\n", file.joints.size());
    std::printf("  SceneRoots: %zu\n", file.scene_roots.size());
    std::printf("  AnimClips:  %zu (channels=%zu, curves=%zu, max_duration=%.2f)\n",
                file.anim_clips.size(),
                file.anim_channels.size(),
                file.anim_curves.size(),
                max_anim_duration);

    if (!file.textures.empty()) {
        std::printf("  Texture list:\n");
        for (const auto& t : file.textures) {
            std::printf("    - %s -> %s (alpha=%.1f%s)\n",
                        t.name.c_str(),
                        t.filename.c_str(),
                        t.alpha_flag,
                        t.is_legacy_5word ? ", legacy5w" : "");
        }
    }

    if (show_tree && !file.scene_roots.empty()) {
        std::printf("  Scene graph:\n");
        for (const auto& root : file.scene_roots) {
            print_scene_tree(root, 2);
        }
    }
}

bool export_obj(const osaka::hg::HgFile& file, const fs::path& obj_path, std::string& err) {
    if (obj_path.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(obj_path.parent_path(), ec);
        if (ec) {
            err = "Failed to create output directory: " + ec.message();
            return false;
        }
    }

    const fs::path mtl_path = fs::path(obj_path).replace_extension(".mtl");
    std::ofstream mtl(mtl_path, std::ios::trunc);
    if (!mtl) {
        err = "Failed to open " + mtl_path.string();
        return false;
    }

    std::unordered_map<std::string, const osaka::hg::HgTexture*> tex_by_name;
    for (const auto& t : file.textures) {
        tex_by_name[t.name] = &t;
    }

    mtl << "# Exported by hgm_inspect\n";
    for (const auto& m : file.materials) {
        mtl << "\nnewmtl " << m.name << "\n";
        mtl << "Kd " << m.color0[0] << " " << m.color0[1] << " " << m.color0[2] << "\n";
        mtl << "d " << m.color0[3] << "\n";
        if (m.texture_name != "__NOTEX__") {
            const auto it = tex_by_name.find(m.texture_name);
            if (it != tex_by_name.end()) {
                mtl << "map_Kd " << it->second->filename << "\n";
            }
        }
    }
    mtl.close();

    std::unordered_map<std::string, const osaka::hg::HgGeometry*> geom_by_name;
    for (const auto& g : file.geometries) {
        geom_by_name[g.name] = &g;
    }
    std::unordered_map<std::string, const osaka::hg::HgMesh*> mesh_by_name;
    for (const auto& m : file.meshes) {
        mesh_by_name[m.name] = &m;
    }
    std::unordered_map<std::string, const osaka::hg::HgTransform*> tr_by_name;
    for (const auto& tr : file.transforms) {
        tr_by_name[tr.name] = &tr;
    }
    for (const auto& j : file.joints) {
        tr_by_name[j.transform.name] = &j.transform;
    }

    std::ofstream obj(obj_path, std::ios::trunc);
    if (!obj) {
        err = "Failed to open " + obj_path.string();
        return false;
    }

    obj << std::fixed << std::setprecision(6);
    obj << "# Exported by hgm_inspect\n";
    obj << "mtllib " << mtl_path.filename().string() << "\n";

    size_t v_base = 1;
    auto emit_geometry = [&](const osaka::hg::HgGeometry& g,
                             const std::string& mat_name,
                             const Mat4& world) {
        // Skinned meshes carry bind-pose world vertices; avoid double-transforming them.
        const bool is_skinned =
            !g.vertices.empty() && g.vertices.front().weight_count > 0;
        const Mat4 xform = is_skinned ? mat4_identity() : world;

        obj << "\ng " << g.name << "\n";
        if (!mat_name.empty()) {
            obj << "usemtl " << mat_name << "\n";
        }
        for (const auto& v : g.vertices) {
            const auto p = transform_point(xform, v.pos);
            obj << "v " << p[0] << " " << p[1] << " " << p[2] << "\n";
        }
        for (const auto& v : g.vertices) {
            obj << "vt " << v.uv[0] << " " << (1.0f - v.uv[1]) << "\n";
        }
        for (const auto& v : g.vertices) {
            const auto n = transform_normal(xform, v.normal);
            obj << "vn " << n[0] << " " << n[1] << " " << n[2] << "\n";
        }
        for (const auto& prim : g.primitives) {
            const auto tris = prim.expand_triangles();
            for (size_t i = 0; i + 2 < tris.size(); i += 3) {
                const size_t a = v_base + tris[i];
                const size_t b = v_base + tris[i + 1];
                const size_t c = v_base + tris[i + 2];
                obj << "f " << a << "/" << a << "/" << a << " " << b << "/" << b << "/" << b
                    << " " << c << "/" << c << "/" << c << "\n";
            }
        }
        v_base += g.vertices.size();
    };

    if (!file.scene_roots.empty() && !file.meshes.empty()) {
        auto walk = [&](auto&& self, const osaka::hg::HgSceneNode& node, const Mat4& parent) -> void {
            Mat4 current = parent;
            const auto tr_it = tr_by_name.find(node.name);
            if (tr_it != tr_by_name.end()) {
                current = mat4_mul(parent, trs_matrix(*tr_it->second));
            }
            if (node.node_type == 2u) {
                const auto mesh_it = mesh_by_name.find(node.name);
                if (mesh_it != mesh_by_name.end()) {
                    for (const auto& sub : mesh_it->second->submeshes) {
                        const auto git = geom_by_name.find(sub.geometry_name);
                        if (git != geom_by_name.end()) {
                            emit_geometry(*git->second, sub.material_name, current);
                        }
                    }
                }
            }
            for (const auto& child : node.children) {
                self(self, child, current);
            }
        };
        for (const auto& root : file.scene_roots) {
            walk(walk, root, mat4_identity());
        }
    } else {
        for (const auto& g : file.geometries) {
            emit_geometry(g, "", mat4_identity());
        }
    }

    if (!obj) {
        err = "Write error while exporting " + obj_path.string();
        return false;
    }
    return true;
}

bool export_gltf(const osaka::hg::HgFile& file, const fs::path& gltf_path, std::string& err) {
    if (gltf_path.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(gltf_path.parent_path(), ec);
        if (ec) {
            err = "Failed to create output directory: " + ec.message();
            return false;
        }
    }

    const fs::path bin_path = fs::path(gltf_path).replace_extension(".bin");
    std::vector<uint8_t> bin;

    auto append_aligned = [&](const void* data, size_t byte_len) -> size_t {
        while ((bin.size() % 4u) != 0u) {
            bin.push_back(0);
        }
        const size_t offset = bin.size();
        const auto* p = static_cast<const uint8_t*>(data);
        bin.insert(bin.end(), p, p + byte_len);
        return offset;
    };

    struct BufferView {
        size_t byte_offset = 0;
        size_t byte_length = 0;
        int target = 0; // 34962=ARRAY_BUFFER, 34963=ELEMENT_ARRAY_BUFFER
    };
    struct Accessor {
        size_t buffer_view = 0;
        int component_type = 5126; // 5126=FLOAT, 5125=UNSIGNED_INT
        size_t count = 0;
        std::string type;
        bool has_minmax = false;
        std::array<float, 3> min_v = {0.0f, 0.0f, 0.0f};
        std::array<float, 3> max_v = {0.0f, 0.0f, 0.0f};
    };
    struct GltfPrimitive {
        size_t pos_acc = 0;
        size_t norm_acc = 0;
        size_t uv_acc = 0;
        int color_acc = -1;
        size_t idx_acc = 0;
        int material_idx = -1;
    };
    struct GltfMesh {
        std::string name;
        std::vector<GltfPrimitive> primitives;
    };
    struct GltfNode {
        std::string name;
        int mesh_idx = -1;
        bool has_trs = false;
        std::array<float, 3> t = {0.0f, 0.0f, 0.0f};
        std::array<float, 4> r = {0.0f, 0.0f, 0.0f, 1.0f};
        std::array<float, 3> s = {1.0f, 1.0f, 1.0f};
        std::vector<size_t> children;
    };

    std::vector<BufferView> views;
    std::vector<Accessor> accessors;
    std::vector<GltfMesh> gltf_meshes;
    std::vector<GltfNode> gltf_nodes;
    std::vector<size_t> root_node_indices;

    std::unordered_map<std::string, const osaka::hg::HgGeometry*> geom_by_name;
    for (const auto& g : file.geometries) {
        geom_by_name[g.name] = &g;
    }
    std::unordered_map<std::string, int> mat_idx_by_name;
    for (size_t i = 0; i < file.materials.size(); ++i) {
        mat_idx_by_name[file.materials[i].name] = static_cast<int>(i);
    }
    std::unordered_map<std::string, const osaka::hg::HgTransform*> tr_by_name;
    for (const auto& tr : file.transforms) {
        tr_by_name[tr.name] = &tr;
    }
    for (const auto& j : file.joints) {
        tr_by_name[j.transform.name] = &j.transform;
    }

    auto add_geometry_primitive = [&](const osaka::hg::HgGeometry& g, int mat_idx,
                                      std::vector<GltfPrimitive>& out_prims) {
        if (g.vertices.empty()) {
            return;
        }
        std::vector<uint32_t> all_tris;
        for (const auto& p : g.primitives) {
            const auto tris = p.expand_triangles();
            all_tris.insert(all_tris.end(), tris.begin(), tris.end());
        }
        if (all_tris.empty()) {
            return;
        }

        std::vector<float> pos;
        std::vector<float> norm;
        std::vector<float> uv;
        std::vector<float> col;
        pos.reserve(g.vertices.size() * 3u);
        norm.reserve(g.vertices.size() * 3u);
        uv.reserve(g.vertices.size() * 2u);
        const bool has_color = g.vertices.front().has_color;
        if (has_color) {
            col.reserve(g.vertices.size() * 4u);
        }

        std::array<float, 3> min_v = {
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max(),
        };
        std::array<float, 3> max_v = {
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest(),
        };

        for (const auto& v : g.vertices) {
            for (int k = 0; k < 3; ++k) {
                pos.push_back(v.pos[k]);
                min_v[static_cast<size_t>(k)] = std::min(min_v[static_cast<size_t>(k)], v.pos[k]);
                max_v[static_cast<size_t>(k)] = std::max(max_v[static_cast<size_t>(k)], v.pos[k]);
                norm.push_back(v.normal[k]);
            }
            uv.push_back(v.uv[0]);
            uv.push_back(v.uv[1]);
            if (has_color) {
                for (int k = 0; k < 4; ++k) {
                    col.push_back(v.color[k]);
                }
            }
        }

        auto push_vec_acc = [&](const void* ptr,
                                size_t byte_len,
                                size_t count,
                                const char* type,
                                int comp_type,
                                int target,
                                bool set_mm) -> size_t {
            const size_t bv_idx = views.size();
            const size_t off = append_aligned(ptr, byte_len);
            views.push_back(BufferView{off, byte_len, target});
            const size_t acc_idx = accessors.size();
            Accessor acc{bv_idx, comp_type, count, type, set_mm, min_v, max_v};
            accessors.push_back(std::move(acc));
            return acc_idx;
        };

        GltfPrimitive gp;
        gp.pos_acc = push_vec_acc(pos.data(), pos.size() * 4u, g.vertices.size(), "VEC3", 5126, 34962, true);
        gp.norm_acc = push_vec_acc(norm.data(), norm.size() * 4u, g.vertices.size(), "VEC3", 5126, 34962, false);
        gp.uv_acc = push_vec_acc(uv.data(), uv.size() * 4u, g.vertices.size(), "VEC2", 5126, 34962, false);
        if (has_color) {
            gp.color_acc = static_cast<int>(
                push_vec_acc(col.data(), col.size() * 4u, g.vertices.size(), "VEC4", 5126, 34962, false));
        }
        gp.idx_acc = push_vec_acc(
            all_tris.data(), all_tris.size() * 4u, all_tris.size(), "SCALAR", 5125, 34963, false);
        gp.material_idx = mat_idx;
        out_prims.push_back(gp);
    };

    std::unordered_map<std::string, int> mesh_idx_by_name;
    for (const auto& m : file.meshes) {
        GltfMesh gm;
        gm.name = m.name;
        for (const auto& sub : m.submeshes) {
            const auto git = geom_by_name.find(sub.geometry_name);
            if (git == geom_by_name.end()) {
                continue;
            }
            int mat_idx = -1;
            const auto mit = mat_idx_by_name.find(sub.material_name);
            if (mit != mat_idx_by_name.end()) {
                mat_idx = mit->second;
            }
            add_geometry_primitive(*git->second, mat_idx, gm.primitives);
        }
        if (!gm.primitives.empty()) {
            mesh_idx_by_name[m.name] = static_cast<int>(gltf_meshes.size());
            gltf_meshes.push_back(std::move(gm));
        }
    }

    if (!file.scene_roots.empty() && !gltf_meshes.empty()) {
        auto add_node = [&](auto&& self, const osaka::hg::HgSceneNode& src) -> size_t {
            const size_t idx = gltf_nodes.size();
            gltf_nodes.push_back(GltfNode{});
            gltf_nodes[idx].name = src.name;
            if (src.node_type == 2u) {
                const auto mit = mesh_idx_by_name.find(src.name);
                if (mit != mesh_idx_by_name.end()) {
                    gltf_nodes[idx].mesh_idx = mit->second;
                }
            }
            const auto tit = tr_by_name.find(src.name);
            if (tit != tr_by_name.end()) {
                const auto& tr = *tit->second;
                gltf_nodes[idx].has_trs = true;
                gltf_nodes[idx].t = {tr.translate[0], tr.translate[1], tr.translate[2]};
                gltf_nodes[idx].r = euler_xyz_to_quat(tr.rotate[0], tr.rotate[1], tr.rotate[2]);
                gltf_nodes[idx].s = {tr.scale[0], tr.scale[1], tr.scale[2]};
            }
            for (const auto& child : src.children) {
                const size_t cidx = self(self, child);
                gltf_nodes[idx].children.push_back(cidx);
            }
            return idx;
        };
        for (const auto& root : file.scene_roots) {
            root_node_indices.push_back(add_node(add_node, root));
        }
    } else if (!file.geometries.empty()) {
        for (const auto& g : file.geometries) {
            GltfMesh gm;
            gm.name = g.name;
            add_geometry_primitive(g, -1, gm.primitives);
            if (!gm.primitives.empty()) {
                const int midx = static_cast<int>(gltf_meshes.size());
                gltf_meshes.push_back(std::move(gm));
                GltfNode n;
                n.name = g.name;
                n.mesh_idx = midx;
                root_node_indices.push_back(gltf_nodes.size());
                gltf_nodes.push_back(std::move(n));
            }
        }
    }

    std::ofstream bin_out(bin_path, std::ios::binary | std::ios::trunc);
    if (!bin_out) {
        err = "Failed to open " + bin_path.string();
        return false;
    }
    if (!bin.empty()) {
        bin_out.write(reinterpret_cast<const char*>(bin.data()),
                      static_cast<std::streamsize>(bin.size()));
    }
    bin_out.close();

    std::ofstream out(gltf_path, std::ios::trunc);
    if (!out) {
        err = "Failed to open " + gltf_path.string();
        return false;
    }
    out << std::fixed << std::setprecision(6);
    out << "{\n";
    out << "  \"asset\": { \"version\": \"2.0\", \"generator\": \"OsakaSimulatorRecomp hgm_inspect\" },\n";
    out << "  \"scene\": 0,\n";
    out << "  \"scenes\": [{ \"nodes\": [";
    for (size_t i = 0; i < root_node_indices.size(); ++i) {
        if (i > 0) {
            out << ", ";
        }
        out << root_node_indices[i];
    }
    out << "] }],\n";

    out << "  \"nodes\": [\n";
    for (size_t i = 0; i < gltf_nodes.size(); ++i) {
        const auto& n = gltf_nodes[i];
        out << "    { \"name\": \"" << json_escape(n.name) << "\"";
        if (n.mesh_idx >= 0) {
            out << ", \"mesh\": " << n.mesh_idx;
        }
        if (n.has_trs) {
            out << ", \"translation\": [" << n.t[0] << ", " << n.t[1] << ", " << n.t[2] << "]";
            out << ", \"rotation\": [" << n.r[0] << ", " << n.r[1] << ", " << n.r[2] << ", " << n.r[3] << "]";
            out << ", \"scale\": [" << n.s[0] << ", " << n.s[1] << ", " << n.s[2] << "]";
        }
        if (!n.children.empty()) {
            out << ", \"children\": [";
            for (size_t c = 0; c < n.children.size(); ++c) {
                if (c > 0) {
                    out << ", ";
                }
                out << n.children[c];
            }
            out << "]";
        }
        out << " }" << (i + 1 < gltf_nodes.size() ? "," : "") << "\n";
    }
    out << "  ],\n";

    out << "  \"materials\": [\n";
    for (size_t i = 0; i < file.materials.size(); ++i) {
        const auto& m = file.materials[i];
        out << "    { \"name\": \"" << json_escape(m.name) << "\", "
            << "\"pbrMetallicRoughness\": { \"baseColorFactor\": ["
            << std::clamp(m.color0[0], 0.0f, 1.0f) << ", "
            << std::clamp(m.color0[1], 0.0f, 1.0f) << ", "
            << std::clamp(m.color0[2], 0.0f, 1.0f) << ", "
            << std::clamp(m.color0[3], 0.0f, 1.0f)
            << "], \"metallicFactor\": 0.0, \"roughnessFactor\": 1.0 }, \"doubleSided\": true }"
            << (i + 1 < file.materials.size() ? "," : "") << "\n";
    }
    out << "  ],\n";

    out << "  \"meshes\": [\n";
    for (size_t i = 0; i < gltf_meshes.size(); ++i) {
        const auto& m = gltf_meshes[i];
        out << "    { \"name\": \"" << json_escape(m.name) << "\", \"primitives\": [\n";
        for (size_t p = 0; p < m.primitives.size(); ++p) {
            const auto& pr = m.primitives[p];
            out << "      { \"attributes\": { \"POSITION\": " << pr.pos_acc
                << ", \"NORMAL\": " << pr.norm_acc << ", \"TEXCOORD_0\": " << pr.uv_acc;
            if (pr.color_acc >= 0) {
                out << ", \"COLOR_0\": " << pr.color_acc;
            }
            out << " }, \"indices\": " << pr.idx_acc;
            if (pr.material_idx >= 0) {
                out << ", \"material\": " << pr.material_idx;
            }
            out << " }" << (p + 1 < m.primitives.size() ? "," : "") << "\n";
        }
        out << "    ]}" << (i + 1 < gltf_meshes.size() ? "," : "") << "\n";
    }
    out << "  ],\n";

    out << "  \"accessors\": [\n";
    for (size_t i = 0; i < accessors.size(); ++i) {
        const auto& a = accessors[i];
        out << "    { \"bufferView\": " << a.buffer_view
            << ", \"componentType\": " << a.component_type
            << ", \"count\": " << a.count
            << ", \"type\": \"" << a.type << "\"";
        if (a.has_minmax) {
            out << ", \"min\": [" << a.min_v[0] << ", " << a.min_v[1] << ", " << a.min_v[2] << "]"
                << ", \"max\": [" << a.max_v[0] << ", " << a.max_v[1] << ", " << a.max_v[2] << "]";
        }
        out << " }" << (i + 1 < accessors.size() ? "," : "") << "\n";
    }
    out << "  ],\n";

    out << "  \"bufferViews\": [\n";
    for (size_t i = 0; i < views.size(); ++i) {
        const auto& v = views[i];
        out << "    { \"buffer\": 0, \"byteOffset\": " << v.byte_offset
            << ", \"byteLength\": " << v.byte_length << ", \"target\": " << v.target << " }"
            << (i + 1 < views.size() ? "," : "") << "\n";
    }
    out << "  ],\n";

    out << "  \"buffers\": [{ \"uri\": \"" << json_escape(bin_path.filename().string())
        << "\", \"byteLength\": " << bin.size() << " }]\n";
    out << "}\n";

    if (!out) {
        err = "Write error while exporting " + gltf_path.string();
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path file_path;
    fs::path data_dir = "Osaka Simulator FINAL";
    std::string archive_id;
    std::string entry_key;
    fs::path obj_out;
    fs::path gltf_out;
    bool show_tree = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        }
        if (arg == "--tree") {
            show_tree = true;
        } else if (arg == "--file" && i + 1 < argc) {
            file_path = argv[++i];
        } else if (arg == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (arg == "--archive" && i + 1 < argc) {
            archive_id = argv[++i];
        } else if (arg == "--entry" && i + 1 < argc) {
            entry_key = argv[++i];
        } else if (arg == "--export-obj" && i + 1 < argc) {
            obj_out = argv[++i];
        } else if (arg == "--export-gltf" && i + 1 < argc) {
            gltf_out = argv[++i];
        } else {
            std::fprintf(stderr, "[error] Unknown or incomplete option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (!obj_out.empty() && is_path_within(obj_out, data_dir)) {
        std::fprintf(stderr, "[error] Refusing to write inside --data-dir\n");
        return 1;
    }
    if (!gltf_out.empty() && is_path_within(gltf_out, data_dir)) {
        std::fprintf(stderr, "[error] Refusing to write inside --data-dir\n");
        return 1;
    }

    std::vector<uint8_t> raw_bytes;
    std::string label;

    if (!file_path.empty()) {
        std::ifstream f(file_path, std::ios::binary | std::ios::ate);
        if (!f) {
            std::fprintf(stderr, "[error] Failed to open %s\n", file_path.string().c_str());
            return 1;
        }
        const auto sz = f.tellg();
        raw_bytes.resize(static_cast<size_t>(sz));
        f.seekg(0, std::ios::beg);
        if (!raw_bytes.empty() && !f.read(reinterpret_cast<char*>(raw_bytes.data()), sz)) {
            std::fprintf(stderr, "[error] Failed to read %s\n", file_path.string().c_str());
            return 1;
        }
        label = file_path.string();
    } else if (!archive_id.empty() && !entry_key.empty()) {
        const auto* desc = osaka::assets::find_archive(archive_id);
        if (!desc) {
            std::fprintf(stderr, "[error] Unknown archive: %s\n", archive_id.c_str());
            return 1;
        }
        osaka::assets::BinArchive archive;
        std::string err;
        if (!archive.load(data_dir, *desc, &err)) {
            std::fprintf(stderr, "[error] %s\n", err.c_str());
            return 1;
        }
        const auto slice = archive.find(entry_key);
        if (slice.empty()) {
            std::fprintf(stderr,
                         "[error] Entry '%s' not found in %s\n",
                         entry_key.c_str(),
                         desc->id);
            return 1;
        }
        raw_bytes.assign(slice.begin(), slice.end());
        label = std::string(desc->id) + "/" + osaka::assets::normalize_key(entry_key);
    } else {
        std::fprintf(stderr, "[error] Specify --file <path> or --archive <id> --entry <key>\n");
        print_usage(argv[0]);
        return 1;
    }

    osaka::hg::HgFile hg_file;
    std::string err;
    if (!osaka::hg::parse_hg_stream(raw_bytes, hg_file, 0xFFFFFFFFu, &err)) {
        std::fprintf(stderr, "[error] Parse failed: %s\n", err.c_str());
        return 1;
    }
    if (!osaka::hg::validate_hg_file(hg_file, &err)) {
        std::fprintf(stderr, "[error] Validation failed: %s\n", err.c_str());
        return 1;
    }

    print_summary(hg_file, label, show_tree);

    if (!obj_out.empty()) {
        if (!export_obj(hg_file, obj_out, err)) {
            std::fprintf(stderr, "[error] OBJ export failed: %s\n", err.c_str());
            return 1;
        }
        std::printf("[ok] Exported OBJ -> %s\n", obj_out.string().c_str());
    }

    if (!gltf_out.empty()) {
        if (!export_gltf(hg_file, gltf_out, err)) {
            std::fprintf(stderr, "[error] glTF export failed: %s\n", err.c_str());
            return 1;
        }
        std::printf("[ok] Exported glTF 2.0 -> %s\n", gltf_out.string().c_str());
    }

    return 0;
}
