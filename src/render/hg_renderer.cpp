#include "render/hg_renderer.h"

#include "render/tga_loader.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace osaka::render {

namespace {

struct GpuVertex {
    float pos[3];
    float normal[3];
    float color[4];
    float uv[2];
    float weights[4];
    uint32_t bone_indices[4];
};

GLuint upload_rgba_texture(const osaka::gl::Functions& gl,
                           uint32_t width,
                           uint32_t height,
                           const uint8_t* rgba) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D,
                 0,
                 GL_RGBA8,
                 static_cast<GLsizei>(width),
                 static_cast<GLsizei>(height),
                 0,
                 GL_RGBA,
                 GL_UNSIGNED_BYTE,
                 rgba);
    gl.GenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

} // namespace

// --- HgSceneState ---

void HgSceneState::init_from_file(osaka::hg::HgFile file) {
    file_ = std::move(file);
    nodes_.clear();
    node_by_name_.clear();
    geom_by_name_.clear();
    mat_by_name_.clear();
    tex_by_name_.clear();
    vis_overrides_.clear();

    for (size_t i = 0; i < file_.geometries.size(); ++i) {
        geom_by_name_[file_.geometries[i].name] = static_cast<int>(i);
    }
    for (size_t i = 0; i < file_.materials.size(); ++i) {
        mat_by_name_[file_.materials[i].name] = static_cast<int>(i);
    }
    for (size_t i = 0; i < file_.textures.size(); ++i) {
        tex_by_name_[file_.textures[i].name] = static_cast<int>(i);
    }

    std::unordered_map<std::string, int> mesh_by_name;
    for (size_t i = 0; i < file_.meshes.size(); ++i) {
        mesh_by_name[file_.meshes[i].name] = static_cast<int>(i);
    }
    std::unordered_map<std::string, const osaka::hg::HgTransform*> tr_by_name;
    for (const auto& tr : file_.transforms) {
        tr_by_name[tr.name] = &tr;
    }
    std::unordered_map<std::string, const osaka::hg::HgJoint*> joint_by_name;
    for (const auto& j : file_.joints) {
        joint_by_name[j.transform.name] = &j;
    }

    auto flatten = [&](auto&& self, const osaka::hg::HgSceneNode& src, int parent_idx) -> void {
        const int idx = static_cast<int>(nodes_.size());
        RuntimeNode rn;
        rn.name = src.name;
        rn.node_type = src.node_type;
        rn.parent_index = parent_idx;

        if (src.node_type == 2u) {
            const auto mit = mesh_by_name.find(src.name);
            if (mit != mesh_by_name.end()) {
                rn.mesh_index = mit->second;
            }
        }

        const auto jit = joint_by_name.find(src.name);
        if (jit != joint_by_name.end()) {
            const auto& j = *jit->second;
            rn.is_joint = true;
            rn.rest_visible = (j.transform.visible != 0u);
            std::memcpy(rn.rest_t, j.transform.translate, sizeof(rn.rest_t));
            std::memcpy(rn.rest_r, j.transform.rotate, sizeof(rn.rest_r));
            std::memcpy(rn.rest_s, j.transform.scale, sizeof(rn.rest_s));
            rn.inv_bind = mat4_from_row_major(j.inv_bind_matrix);
        } else {
            const auto tit = tr_by_name.find(src.name);
            if (tit != tr_by_name.end()) {
                const auto& t = *tit->second;
                rn.rest_visible = (t.visible != 0u);
                std::memcpy(rn.rest_t, t.translate, sizeof(rn.rest_t));
                std::memcpy(rn.rest_r, t.rotate, sizeof(rn.rest_r));
                std::memcpy(rn.rest_s, t.scale, sizeof(rn.rest_s));
            }
        }

        nodes_.push_back(std::move(rn));
        node_by_name_.emplace(src.name, idx);

        for (const auto& child : src.children) {
            self(self, child, idx);
        }
    };

    for (const auto& root : file_.scene_roots) {
        flatten(flatten, root, -1);
    }

    reset_to_rest_pose();
    update_world_matrices();
}

void HgSceneState::reset_to_rest_pose() {
    for (auto& n : nodes_) {
        n.cur_visible = n.rest_visible;
        std::memcpy(n.cur_t, n.rest_t, sizeof(n.cur_t));
        std::memcpy(n.cur_r, n.rest_r, sizeof(n.cur_r));
        std::memcpy(n.cur_s, n.rest_s, sizeof(n.cur_s));
        n.cur_q = Quat{};
        n.use_cur_quat = false;
    }
}

HgSceneState::PoseSnapshot HgSceneState::capture_pose() const {
    PoseSnapshot snap;
    snap.nodes.resize(nodes_.size());
    for (size_t i = 0; i < nodes_.size(); ++i) {
        const auto& n = nodes_[i];
        auto& dst = snap.nodes[i];
        std::memcpy(dst.t, n.cur_t, sizeof(dst.t));
        dst.q = n.use_cur_quat ? n.cur_q : quat_from_hg_euler(n.cur_r);
        std::memcpy(dst.s, n.cur_s, sizeof(dst.s));
    }
    return snap;
}

void HgSceneState::blend_from_pose(const PoseSnapshot& from, float alpha) {
    if (from.nodes.size() != nodes_.size()) {
        return;
    }
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    for (size_t i = 0; i < nodes_.size(); ++i) {
        auto& n = nodes_[i];
        const auto& f = from.nodes[i];
        for (int k = 0; k < 3; ++k) {
            n.cur_t[k] = f.t[k] + (n.cur_t[k] - f.t[k]) * a;
            n.cur_s[k] = f.s[k] + (n.cur_s[k] - f.s[k]) * a;
        }
        const Quat q_target = n.use_cur_quat ? n.cur_q : quat_from_hg_euler(n.cur_r);
        n.cur_q = quat_slerp(f.q, q_target, a);
        n.use_cur_quat = true;
    }
}

size_t HgSceneState::apply_animation(const osaka::hg::HgFile& anim_file, float time, bool loop) {
    std::unordered_map<std::string_view, const osaka::hg::HgAnimCurve*> curve_map;
    curve_map.reserve(anim_file.anim_curves.size());
    float max_dur = 0.0f;
    for (const auto& c : anim_file.anim_curves) {
        curve_map.emplace(c.name, &c);
        max_dur = std::max(max_dur, c.total_duration());
    }

    // Matches Hg_AnimClip_Apply (VA 0x0045D3F0) time wrapping into [0, max_dur).
    float eval_t = time;
    if (max_dur > 0.0f) {
        if (loop) {
            eval_t = std::fmod(time, max_dur);
            if (eval_t < 0.0f) {
                eval_t += max_dur;
            }
            if (eval_t >= max_dur) {
                eval_t = 0.0f;
            }
        } else {
            eval_t = std::clamp(time, 0.0f, max_dur);
        }
    }

    // Original MotionPlayer_Update (VA 0x00403460) truncates playback time to integer
    // frames via __ftol (VA 0x004034F4) because Maya-exported .hga Euler curves contain
    // 1-frame gimbal equivalence flips (e.g. (0, ry, 0) <-> (pi, pi-ry, pi)) and +-2pi
    // branch cuts on osakaRoot and limb joints.
    // For smooth sub-frame playback without 1-frame flips, sample Euler triples at the
    // bracketing integer frames [t0, t1] and SLERP in SO(3).
    const float t0 = std::floor(eval_t);
    const float frac = eval_t - t0;
    const bool has_frac = (frac > 1e-6f);
    const float t1 = (max_dur > 0.0f) ? std::min(t0 + 1.0f, max_dur) : (t0 + 1.0f);

    struct RotBracket {
        float r0[3] = {0.0f, 0.0f, 0.0f};
        float r1[3] = {0.0f, 0.0f, 0.0f};
    };
    std::unordered_map<size_t, RotBracket> rot_brackets;

    size_t applied = 0;
    for (const auto& ch : anim_file.anim_channels) {
        if (ch.target_type != 4u && ch.target_type != 11u) {
            continue;
        }
        const auto nit = node_by_name_.find(ch.target_name);
        if (nit == node_by_name_.end()) {
            continue;
        }
        const auto cit = curve_map.find(ch.curve_name);
        if (cit == curve_map.end()) {
            continue;
        }

        const size_t node_idx = static_cast<size_t>(nit->second);
        RuntimeNode& node = nodes_[node_idx];
        const auto* curve = cit->second;

        switch (ch.property_id) {
        case 0:
            node.cur_t[0] = curve->evaluate(eval_t);
            break;
        case 1:
            node.cur_t[1] = curve->evaluate(eval_t);
            break;
        case 2:
            node.cur_t[2] = curve->evaluate(eval_t);
            break;
        case 3:
        case 4:
        case 5: {
            const uint32_t axis = ch.property_id - 3u;
            if (!has_frac) {
                node.cur_r[axis] = curve->evaluate(eval_t);
                node.use_cur_quat = false;
            } else {
                auto it = rot_brackets.find(node_idx);
                if (it == rot_brackets.end()) {
                    RotBracket rb;
                    std::memcpy(rb.r0, node.cur_r, sizeof(rb.r0));
                    std::memcpy(rb.r1, node.cur_r, sizeof(rb.r1));
                    it = rot_brackets.emplace(node_idx, rb).first;
                }
                it->second.r0[axis] = curve->evaluate(t0);
                it->second.r1[axis] = curve->evaluate(t1);
            }
            break;
        }
        case 6:
            node.cur_s[0] = curve->evaluate(eval_t);
            break;
        case 7:
            node.cur_s[1] = curve->evaluate(eval_t);
            break;
        case 8:
            node.cur_s[2] = curve->evaluate(eval_t);
            break;
        case 9:
        case 13:
            node.cur_visible = (curve->evaluate(eval_t) >= 0.5f);
            break;
        default:
            continue;
        }
        ++applied;
    }

    for (const auto& [node_idx, rb] : rot_brackets) {
        RuntimeNode& node = nodes_[node_idx];
        const Quat q0 = quat_from_hg_euler(rb.r0);
        const Quat q1 = quat_from_hg_euler(rb.r1);
        node.cur_q = quat_slerp(q0, q1, frac);
        node.use_cur_quat = true;
        std::memcpy(node.cur_r, (frac < 0.5f) ? rb.r0 : rb.r1, sizeof(node.cur_r));
    }

    return applied;
}

void HgSceneState::update_world_matrices(const Mat4& root_transform) {
    // nodes_ is flattened in preorder (parents strictly precede children).
    for (auto& n : nodes_) {
        const Mat4 local = n.use_cur_quat ? mat4_hg_tqs(n.cur_t, n.cur_q, n.cur_s)
                                          : mat4_hg_trs(n.cur_t, n.cur_r, n.cur_s);
        bool vis = n.cur_visible;
        const auto ov = vis_overrides_.find(n.name);
        if (ov != vis_overrides_.end()) {
            vis = ov->second;
        }

        if (n.parent_index < 0) {
            n.world = mat4_mul(local, root_transform);
            n.effective_visible = vis;
        } else {
            const auto& parent = nodes_[static_cast<size_t>(n.parent_index)];
            n.world = mat4_mul(local, parent.world);
            n.effective_visible = vis && parent.effective_visible;
        }
    }
}

void HgSceneState::compute_bone_palette(const osaka::hg::HgMaterial& mat,
                                        std::vector<Mat4>& out_palette) const {
    out_palette.resize(mat.bone_names.size());
    for (size_t i = 0; i < mat.bone_names.size(); ++i) {
        const int nidx = find_node(mat.bone_names[i]);
        if (nidx >= 0) {
            const auto& joint = nodes_[static_cast<size_t>(nidx)];
            out_palette[i] = mat4_mul(joint.inv_bind, joint.world);
        } else {
            out_palette[i] = mat4_identity();
        }
    }
}

int HgSceneState::find_node(std::string_view name) const {
    const auto it = node_by_name_.find(std::string(name));
    return (it == node_by_name_.end()) ? -1 : it->second;
}

int HgSceneState::find_geometry(std::string_view name) const {
    const auto it = geom_by_name_.find(std::string(name));
    return (it == geom_by_name_.end()) ? -1 : it->second;
}

int HgSceneState::find_material(std::string_view name) const {
    const auto it = mat_by_name_.find(std::string(name));
    return (it == mat_by_name_.end()) ? -1 : it->second;
}

int HgSceneState::find_texture(std::string_view name) const {
    const auto it = tex_by_name_.find(std::string(name));
    return (it == tex_by_name_.end()) ? -1 : it->second;
}

void HgSceneState::set_node_visible_override(std::string_view name, bool visible) {
    vis_overrides_[std::string(name)] = visible;
}

void HgSceneState::clear_visible_overrides() {
    vis_overrides_.clear();
}

void HgSceneState::set_node_rest_scale(std::string_view name, float sx, float sy, float sz) {
    const int idx = find_node(name);
    if (idx < 0) {
        return;
    }
    auto& n = nodes_[static_cast<size_t>(idx)];
    n.rest_s[0] = sx;
    n.rest_s[1] = sy;
    n.rest_s[2] = sz;
    n.cur_s[0] = sx;
    n.cur_s[1] = sy;
    n.cur_s[2] = sz;
}

void HgSceneState::set_node_current_translation(std::string_view name,
                                                float tx,
                                                float ty,
                                                float tz) {
    const int idx = find_node(name);
    if (idx < 0) {
        return;
    }
    auto& n = nodes_[static_cast<size_t>(idx)];
    n.cur_t[0] = tx;
    n.cur_t[1] = ty;
    n.cur_t[2] = tz;
}

void HgSceneState::set_node_current_rotation(std::string_view name,
                                             float rx,
                                             float ry,
                                             float rz) {
    const int idx = find_node(name);
    if (idx < 0) {
        return;
    }
    auto& n = nodes_[static_cast<size_t>(idx)];
    n.cur_r[0] = rx;
    n.cur_r[1] = ry;
    n.cur_r[2] = rz;
    n.use_cur_quat = false;
}

void HgSceneState::set_node_current_scale(std::string_view name, float sx, float sy, float sz) {
    const int idx = find_node(name);
    if (idx < 0) {
        return;
    }
    auto& n = nodes_[static_cast<size_t>(idx)];
    n.cur_s[0] = sx;
    n.cur_s[1] = sy;
    n.cur_s[2] = sz;
}

Vec3 HgSceneState::node_world_position(std::string_view name) const {
    const int idx = find_node(name);
    if (idx < 0) {
        return {0.0f, 0.0f, 0.0f};
    }
    const auto& w = nodes_[static_cast<size_t>(idx)].world;
    return {w.m[3][0], w.m[3][1], w.m[3][2]};
}

Mat4 HgSceneState::node_world_matrix(std::string_view name) const {
    const int idx = find_node(name);
    if (idx < 0) {
        return mat4_identity();
    }
    return nodes_[static_cast<size_t>(idx)].world;
}

Vec3 HgSceneState::node_rest_translation(std::string_view name) const {
    const int idx = find_node(name);
    if (idx < 0) {
        return {0.0f, 0.0f, 0.0f};
    }
    const auto& n = nodes_[static_cast<size_t>(idx)];
    return {n.rest_t[0], n.rest_t[1], n.rest_t[2]};
}

// --- TextureCache ---

bool TextureCache::init(const osaka::gl::Functions& gl,
                        const std::vector<osaka::assets::BinArchive>* texture_archives) {
    // Always discard any cached texture IDs before re-initializing (e.g. after GL context recreate).
    cache_.clear();
    white_tex_ = GpuTexture{};
    archives_ = texture_archives;
    const uint8_t white_px[4] = {255, 255, 255, 255};
    white_tex_.id = upload_rgba_texture(gl, 1, 1, white_px);
    white_tex_.width = 1;
    white_tex_.height = 1;
    white_tex_.has_alpha = false;
    return white_tex_.id != 0;
}

void TextureCache::reset_handles() {
    cache_.clear();
    white_tex_ = GpuTexture{};
}

void TextureCache::destroy() {
    for (auto& [k, tex] : cache_) {
        if (tex.id != 0 && tex.id != white_tex_.id) {
            glDeleteTextures(1, &tex.id);
        }
    }
    cache_.clear();
    if (white_tex_.id != 0) {
        glDeleteTextures(1, &white_tex_.id);
        white_tex_.id = 0;
    }
}

TextureCache::GpuTexture TextureCache::get_or_load(const osaka::gl::Functions& gl,
                                                   std::string_view filename_or_key) {
    if (filename_or_key.empty() || filename_or_key == "__NOTEX__" ||
        filename_or_key == "dummyTex") {
        return white_tex_;
    }

    const std::string key = osaka::assets::normalize_key(filename_or_key);
    const auto it = cache_.find(key);
    if (it != cache_.end()) {
        return it->second;
    }

    if (archives_ != nullptr) {
        for (const auto& arch : *archives_) {
            const auto bytes = arch.find(key);
            if (!bytes.empty()) {
                RgbaImage img;
                std::string err;
                if (decode_tga(bytes, img, &err)) {
                    GpuTexture gt;
                    gt.id = upload_rgba_texture(gl, img.width, img.height, img.pixels.data());
                    gt.width = img.width;
                    gt.height = img.height;
                    gt.has_alpha = img.has_alpha_channel;
                    cache_.emplace(key, gt);
                    return gt;
                }
                std::fprintf(stderr,
                             "[TextureCache] TGA decode error for '%s': %s\n",
                             key.c_str(),
                             err.c_str());
                break;
            }
        }
    }

    cache_.emplace(key, white_tex_);
    return white_tex_;
}

TextureCache::GpuTexture TextureCache::register_rgba(const osaka::gl::Functions& gl,
                                                     std::string_view key_name,
                                                     uint32_t width,
                                                     uint32_t height,
                                                     const uint8_t* rgba,
                                                     bool has_alpha) {
    if (rgba == nullptr || width == 0u || height == 0u) {
        return white_tex_;
    }
    const std::string key = osaka::assets::normalize_key(key_name);
    const auto it = cache_.find(key);
    if (it != cache_.end() && it->second.id != 0u && it->second.id != white_tex_.id) {
        glDeleteTextures(1, &it->second.id);
    }
    GpuTexture gt;
    gt.id = upload_rgba_texture(gl, width, height, rgba);
    gt.width = width;
    gt.height = height;
    gt.has_alpha = has_alpha;
    cache_[key] = gt;
    return gt;
}

// --- HgGpuModel ---

bool HgGpuModel::upload(const osaka::gl::Functions& gl, const HgSceneState& state) {
    destroy(gl);
    const auto& geoms = state.file().geometries;
    geometries_.resize(geoms.size());

    for (size_t i = 0; i < geoms.size(); ++i) {
        const auto& src = geoms[i];
        GpuGeometry& dst = geometries_[i];
        dst.double_sided = src.double_sided;

        if (src.vertices.empty()) {
            continue;
        }
        dst.weight_count = src.vertices.front().weight_count;
        dst.has_color = src.vertices.front().has_color;

        std::vector<GpuVertex> verts(src.vertices.size());
        for (size_t v = 0; v < src.vertices.size(); ++v) {
            const auto& sv = src.vertices[v];
            auto& dv = verts[v];
            std::memcpy(dv.pos, sv.pos, sizeof(dv.pos));
            std::memcpy(dv.normal, sv.normal, sizeof(dv.normal));
            std::memcpy(dv.color, sv.color, sizeof(dv.color));
            std::memcpy(dv.uv, sv.uv, sizeof(dv.uv));
            std::memcpy(dv.weights, sv.weights, sizeof(dv.weights));
            for (int k = 0; k < 4; ++k) {
                dv.bone_indices[k] = sv.bone_indices[k];
            }
        }

        std::vector<uint32_t> indices;
        for (const auto& p : src.primitives) {
            const auto tris = p.expand_triangles();
            indices.insert(indices.end(), tris.begin(), tris.end());
        }
        dst.index_count = static_cast<GLsizei>(indices.size());
        if (indices.empty()) {
            continue;
        }

        gl.GenVertexArrays(1, &dst.vao);
        gl.BindVertexArray(dst.vao);

        gl.GenBuffers(1, &dst.vbo);
        gl.BindBuffer(GL_ARRAY_BUFFER, dst.vbo);
        gl.BufferData(GL_ARRAY_BUFFER,
                      static_cast<GLsizeiptr>(verts.size() * sizeof(GpuVertex)),
                      verts.data(),
                      GL_STATIC_DRAW);

        gl.GenBuffers(1, &dst.ebo);
        gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, dst.ebo);
        gl.BufferData(GL_ELEMENT_ARRAY_BUFFER,
                      static_cast<GLsizeiptr>(indices.size() * sizeof(uint32_t)),
                      indices.data(),
                      GL_STATIC_DRAW);

        constexpr GLsizei stride = static_cast<GLsizei>(sizeof(GpuVertex));
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<const void*>(offsetof(GpuVertex, pos)));

        gl.EnableVertexAttribArray(1);
        gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<const void*>(offsetof(GpuVertex, normal)));

        gl.EnableVertexAttribArray(2);
        gl.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<const void*>(offsetof(GpuVertex, color)));

        gl.EnableVertexAttribArray(3);
        gl.VertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<const void*>(offsetof(GpuVertex, uv)));

        gl.EnableVertexAttribArray(4);
        gl.VertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<const void*>(offsetof(GpuVertex, weights)));

        gl.EnableVertexAttribArray(5);
        gl.VertexAttribIPointer(5, 4, GL_UNSIGNED_INT, stride,
                                reinterpret_cast<const void*>(offsetof(GpuVertex, bone_indices)));

        gl.BindVertexArray(0);
    }
    return true;
}

void HgGpuModel::destroy(const osaka::gl::Functions& gl) {
    for (auto& g : geometries_) {
        if (g.ebo != 0) {
            gl.DeleteBuffers(1, &g.ebo);
        }
        if (g.vbo != 0) {
            gl.DeleteBuffers(1, &g.vbo);
        }
        if (g.vao != 0) {
            gl.DeleteVertexArrays(1, &g.vao);
        }
    }
    geometries_.clear();
}

void HgGpuModel::reset_gpu_handles() {
    geometries_.clear();
}

void HgGpuModel::set_texture_override(std::string_view logical_tex_name,
                                      std::string_view tga_filename) {
    tex_overrides_[std::string(logical_tex_name)] = std::string(tga_filename);
}

void HgGpuModel::set_material_texture_override(std::string_view material_name,
                                               std::string_view tga_filename) {
    mat_tex_overrides_[std::string(material_name)] = std::string(tga_filename);
}

void HgGpuModel::clear_texture_overrides() {
    tex_overrides_.clear();
    mat_tex_overrides_.clear();
}

std::string HgGpuModel::resolve_texture_filename(const HgSceneState& state,
                                                 std::string_view logical_tex_name,
                                                 std::string_view material_name) const {
    if (!material_name.empty()) {
        const auto mov = mat_tex_overrides_.find(std::string(material_name));
        if (mov != mat_tex_overrides_.end()) {
            return mov->second;
        }
    }
    const auto ov = tex_overrides_.find(std::string(logical_tex_name));
    if (ov != tex_overrides_.end()) {
        return ov->second;
    }
    const int tidx = state.find_texture(logical_tex_name);
    if (tidx >= 0) {
        return state.file().textures[static_cast<size_t>(tidx)].filename;
    }
    return std::string(logical_tex_name);
}

// --- HgRenderer ---

bool HgRenderer::init(const osaka::gl::Functions& gl,
                      const std::vector<osaka::assets::BinArchive>* texture_archives,
                      std::string* error_out) {
    if (!shader_.create(gl, error_out)) {
        return false;
    }
    if (!textures_.init(gl, texture_archives)) {
        if (error_out) {
            *error_out = "Failed to initialize TextureCache";
        }
        return false;
    }
    return true;
}

void HgRenderer::destroy(const osaka::gl::Functions& gl) {
    textures_.destroy();
    shader_.destroy(gl);
}

void HgRenderer::reset_gpu_handles() {
    textures_.reset_handles();
    shader_.reset_handles();
}

void HgRenderer::register_rgba_texture(const osaka::gl::Functions& gl,
                                       std::string_view key_name,
                                       uint32_t width,
                                       uint32_t height,
                                       const uint8_t* rgba,
                                       bool has_alpha) {
    textures_.register_rgba(gl, key_name, width, height, rgba, has_alpha);
}

void HgRenderer::draw_scene(const osaka::gl::Functions& gl,
                            const HgSceneState& state,
                            const HgGpuModel& gpu_model,
                            const Mat4& view_proj,
                            const LightParams& light,
                            bool wireframe,
                            const HgSceneState* skeleton_override,
                            bool force_double_sided) {
    gl.UseProgram(shader_.program);
    gl.UniformMatrix4fv(shader_.u_view_proj, 1, GL_FALSE, view_proj.data());
    gl.Uniform1i(shader_.u_light_mode, static_cast<int>(light.mode));

    const Vec3 ldir = vec3_normalize(light.direction);
    gl.Uniform3fv(shader_.u_light_dir, 1, &ldir.x);
    gl.Uniform3fv(shader_.u_light_pos, 1, &light.position.x);
    gl.Uniform3fv(shader_.u_ambient_color, 1, &light.ambient.x);
    gl.Uniform3fv(shader_.u_light_color, 1, &light.diffuse.x);

    const float global_tint[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const float uv_r0[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    const float uv_r1[4] = {0.0f, 1.0f, 0.0f, 0.0f};
    gl.Uniform4fv(shader_.u_global_tint, 1, global_tint);
    gl.Uniform4fv(shader_.u_uv_row0, 1, uv_r0);
    gl.Uniform4fv(shader_.u_uv_row1, 1, uv_r1);
    gl.Uniform1i(shader_.u_tex0, 0);

#if defined(OSAKA_GLES)
    // GLES 3.0 has no polygon mode and MSAA comes from the EGL config, not glEnable.
    (void)wireframe;
#else
    glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);
    glEnable(GL_MULTISAMPLE);
#endif
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glFrontFace(GL_CCW);
    glCullFace(GL_BACK);

    struct DrawItem {
        const HgSceneState::RuntimeNode* node = nullptr;
        const osaka::hg::HgMaterial* mat = nullptr;
        const HgGpuModel::GpuGeometry* geom = nullptr;
        TextureCache::GpuTexture tex{};
        bool transparent = false;
    };

    std::vector<DrawItem> opaque_items;
    std::vector<DrawItem> transparent_items;

    for (const auto& node : state.nodes()) {
        if (!node.effective_visible || node.mesh_index < 0) {
            continue;
        }
        const auto& mesh = state.file().meshes[static_cast<size_t>(node.mesh_index)];
        for (const auto& sub : mesh.submeshes) {
            const int gidx = state.find_geometry(sub.geometry_name);
            const int midx = state.find_material(sub.material_name);
            if (gidx < 0 || midx < 0) {
                continue;
            }
            const auto& gpu_geom = gpu_model.geometries()[static_cast<size_t>(gidx)];
            if (gpu_geom.vao == 0 || gpu_geom.index_count == 0) {
                continue;
            }
            const auto& mat = state.file().materials[static_cast<size_t>(midx)];
            const std::string tfile =
                gpu_model.resolve_texture_filename(state, mat.texture_name, mat.name);
            const auto tex = textures_.get_or_load(gl, tfile);

            const bool is_trans = tex.has_alpha || (mat.color0[3] < 0.99f);
            DrawItem item{&node, &mat, &gpu_geom, tex, is_trans};
            if (is_trans) {
                transparent_items.push_back(item);
            } else {
                opaque_items.push_back(item);
            }
        }
    }

    std::vector<Mat4> bone_palette;

    auto render_batch = [&](const std::vector<DrawItem>& batch, bool alpha_pass) {
        if (alpha_pass) {
            // Matches Hg_RenderQueue_Flush (VA 0x004715F0): D3DRS_ZWRITEENABLE = FALSE
            // on transparent pass, plus negative polygon offset to prevent coplanar decal Z-fighting.
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(-2.0f, -2.0f);
            gl.Uniform1f(shader_.u_alpha_test, 0.01f);
        } else {
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
            glDisable(GL_POLYGON_OFFSET_FILL);
            gl.Uniform1f(shader_.u_alpha_test, 0.0f);
        }

        for (const auto& item : batch) {
            if (force_double_sided || item.geom->double_sided) {
                glDisable(GL_CULL_FACE);
            } else {
                glEnable(GL_CULL_FACE);
            }

            const bool is_skinned =
                (item.geom->weight_count > 0) && !item.mat->bone_names.empty();
            gl.Uniform1i(shader_.u_weight_count,
                         is_skinned ? static_cast<int>(item.geom->weight_count) : 0);
            gl.Uniform1i(shader_.u_use_vertex_color,
                         (item.mat->shader_type == 5u && item.geom->has_color) ? 1 : 0);
            gl.Uniform1i(shader_.u_constant_mode, (item.mat->shader_type == 0u) ? 1 : 0);
            gl.Uniform4fv(shader_.u_material_color, 1, item.mat->color0);

            if (is_skinned) {
                const HgSceneState& skel = (skeleton_override != nullptr) ? *skeleton_override : state;
                skel.compute_bone_palette(*item.mat, bone_palette);
                const GLsizei count =
                    static_cast<GLsizei>(std::min<size_t>(bone_palette.size(), static_cast<size_t>(HG_MAX_BONES)));
                if (count > 0) {
                    gl.UniformMatrix4fv(shader_.u_bones, count, GL_FALSE, bone_palette[0].data());
                }
            } else {
                gl.UniformMatrix4fv(shader_.u_model, 1, GL_FALSE, item.node->world.data());
            }

            gl.ActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, item.tex.id);

            gl.BindVertexArray(item.geom->vao);
            glDrawElements(GL_TRIANGLES, item.geom->index_count, GL_UNSIGNED_INT, nullptr);
        }
    };

    render_batch(opaque_items, false);
    render_batch(transparent_items, true);

    gl.BindVertexArray(0);
#if !defined(OSAKA_GLES)
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
#endif
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_BLEND);
    // Restore depth writes before next frame's glClear(GL_DEPTH_BUFFER_BIT).
    glDepthMask(GL_TRUE);
}

} // namespace osaka::render
