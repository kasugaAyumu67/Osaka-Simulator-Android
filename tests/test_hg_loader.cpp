// Automated unit + integration tests for Phase 2 (unified Hg .hgm/.hga chunk parser).
// Validates all 44 .hgm models and 185 .hga animations (68,316 chunks) strictly read-only.

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"
#include "hg/hg_loader.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void fail(const std::string& msg) {
    std::fprintf(stderr, "[FAIL] %s\n", msg.c_str());
    ++g_failures;
}

void test_vertex_strides() {
    using osaka::hg::calc_vertex_stride;
    if (calc_vertex_stride(0x00000803u) != 32u) {
        fail("Expected stride 32 for 0x0803");
    }
    if (calc_vertex_stride(0x00000813u) != 48u) {
        fail("Expected stride 48 for 0x0813");
    }
    if (calc_vertex_stride(0x00000CC3u) != 56u) {
        fail("Expected stride 56 for 0x0CC3");
    }
    if (calc_vertex_stride(0x00000DC3u) != 60u) {
        fail("Expected stride 60 for 0x0DC3");
    }
    if (calc_vertex_stride(0x00000FC3u) != 64u) {
        fail("Expected stride 64 for 0x0FC3");
    }
}

void test_strip_expansion() {
    osaka::hg::HgPrimitive prim;
    prim.prim_type = 1u;
    // Strip with degenerate stitch (0,0,1,2,3,3,4) -> triangles: (0,2,1)? wait:
    // i=0: (0,0,1) deg
    // i=1: (0,1,2) odd -> (0,2,1)
    // i=2: (1,2,3) even -> (1,2,3)
    // i=3: (2,3,3) deg
    // i=4: (3,3,4) deg
    prim.indices = {0, 0, 1, 2, 3, 3, 4};
    const auto tris = prim.expand_triangles();
    const std::vector<uint32_t> expected = {0, 2, 1, 1, 2, 3};
    if (tris != expected) {
        fail("HgPrimitive::expand_triangles did not match expected strip unwinding");
    }
}

void test_anim_curve_eval() {
    osaka::hg::HgAnimCurve curve;
    curve.name = "test";
    curve.segments = {
        {0.0f, 10.0f, 5.0f, 2.0f},  // [0..10]: 2 -> 7
        {10.0f, 5.0f, -3.0f, 7.0f}, // [10..15]: 7 -> 4
    };
    auto near_eq = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
    if (!near_eq(curve.total_duration(), 15.0f)) {
        fail("Unexpected curve.total_duration()");
    }
    if (!near_eq(curve.evaluate(-1.0f), 2.0f) || !near_eq(curve.evaluate(5.0f), 4.5f) ||
        !near_eq(curve.evaluate(12.5f), 5.5f) || !near_eq(curve.evaluate(20.0f), 4.0f)) {
        fail("Unexpected curve.evaluate() values");
    }
}

void test_rejects_malformed_stream() {
    osaka::hg::HgFile out;
    std::string err;
    const std::vector<uint8_t> truncated = {0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00};
    if (osaka::hg::parse_hg_stream(truncated, out, 0xFFFFFFFFu, &err)) {
        fail("parse_hg_stream should fail on truncated chunk");
    }
}

void test_all_229_hg_assets(const fs::path& data_dir) {
    size_t model_files = 0;
    size_t anim_files = 0;
    size_t total_chunks = 0;
    size_t total_geoms = 0;
    size_t total_mats = 0;
    size_t total_meshes = 0;
    size_t total_texs = 0;
    size_t total_transforms = 0;
    size_t total_joints = 0;
    size_t total_roots = 0;
    size_t total_clips = 0;
    size_t total_channels = 0;
    size_t total_curves = 0;
    size_t total_verts = 0;
    size_t total_tris = 0;
    bool checked_cloth_springs = false;
    bool checked_screensaver_legacy = false;

    for (const auto& desc : osaka::assets::all_archives()) {
        if (desc.kind != osaka::assets::ArchiveKind::Model &&
            desc.kind != osaka::assets::ArchiveKind::Animation) {
            continue;
        }

        osaka::assets::BinArchive archive;
        std::string err;
        if (!archive.load(data_dir, desc, &err)) {
            fail(err);
            continue;
        }

        for (size_t i = 0; i < desc.entry_count; ++i) {
            const auto& entry = desc.entries[i];
            const auto payload = archive.entry_bytes(i);
            const std::string label = std::string(desc.id) + "/" + entry.key;

            osaka::hg::HgFile hg;
            if (!osaka::hg::parse_hg_stream(payload, hg, 0xFFFFFFFFu, &err)) {
                fail(label + ": parse_hg_stream failed: " + err);
                continue;
            }
            if (!osaka::hg::validate_hg_file(hg, &err)) {
                fail(label + ": validate_hg_file failed: " + err);
                continue;
            }

            if (desc.kind == osaka::assets::ArchiveKind::Model) {
                ++model_files;
            } else {
                ++anim_files;
            }

            total_chunks += hg.total_chunks;
            total_geoms += hg.geometries.size();
            total_mats += hg.materials.size();
            total_meshes += hg.meshes.size();
            total_texs += hg.textures.size();
            total_transforms += hg.transforms.size();
            total_joints += hg.joints.size();
            total_roots += hg.scene_roots.size();
            total_clips += hg.anim_clips.size();
            total_channels += hg.anim_channels.size();
            total_curves += hg.anim_curves.size();

            for (const auto& g : hg.geometries) {
                total_verts += g.vertices.size();
                for (const auto& p : g.primitives) {
                    total_tris += p.expand_triangles().size() / 3u;
                }
            }

            if (std::string_view(entry.key) == "DYNAMICSCLOTHBLUE") {
                bool found_dynamics = false;
                for (const auto& m : hg.materials) {
                    if (m.shader_type >= 6u && m.dynamics_bone_index >= 0 && !m.springs.empty()) {
                        found_dynamics = true;
                    }
                }
                if (!found_dynamics) {
                    fail("DYNAMICSCLOTHBLUE missing expected DynamicsBone / cloth springs");
                }
                checked_cloth_springs = true;
            }

            if (std::string_view(entry.key) == "SCREENSAVER" &&
                desc.kind == osaka::assets::ArchiveKind::Model) {
                if (hg.textures.size() != 1u || !hg.textures[0].is_legacy_5word) {
                    fail("SCREENSAVER.hgm did not detect expected legacy 5-word texture chunk");
                }
                checked_screensaver_legacy = true;
            }
        }
    }

    std::printf("[ok] Parsed %zu .hgm + %zu .hga (%zu chunks, %zu verts, %zu tris, "
                "%zu mats, %zu joints, %zu clips, %zu curves)\n",
                model_files,
                anim_files,
                total_chunks,
                total_verts,
                total_tris,
                total_mats,
                total_joints,
                total_clips,
                total_curves);

    if (model_files != 44u || anim_files != 185u || total_chunks != 68316u ||
        total_geoms != 424u || total_mats != 332u || total_meshes != 240u ||
        total_texs != 81u || total_transforms != 369u || total_joints != 79u ||
        total_roots != 48u || total_clips != 185u || total_channels != 33279u ||
        total_curves != 33279u) {
        fail("Aggregate Hg chunk counts did not match verified 229-file corpus totals");
    }
    if (!checked_cloth_springs || !checked_screensaver_legacy) {
        fail("Missing spot-checks for DYNAMICSCLOTHBLUE or SCREENSAVER");
    }
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path data_dir;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        }
    }

    test_vertex_strides();
    test_strip_expansion();
    test_anim_curve_eval();
    test_rejects_malformed_stream();

    if (!data_dir.empty()) {
        if (fs::exists(data_dir)) {
            test_all_229_hg_assets(data_dir);
        } else {
            std::printf("[skip] Data directory not found (%s)\n", data_dir.string().c_str());
        }
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAILED] %d assertion(s) failed.\n", g_failures);
        return 1;
    }
    return 0;
}
