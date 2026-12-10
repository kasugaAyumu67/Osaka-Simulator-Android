// Automated unit + integration tests for Phase 1 (.bin XOR archives and 509 asset payloads).
// Reads strictly read-only from --data-dir (never modifies original game files).

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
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

uint16_t read_le16(std::span<const uint8_t> s, size_t off) {
    return static_cast<uint16_t>(s[off]) | static_cast<uint16_t>(s[off + 1] << 8);
}

uint32_t read_le32(std::span<const uint8_t> s, size_t off) {
    return static_cast<uint32_t>(s[off]) | (static_cast<uint32_t>(s[off + 1]) << 8) |
           (static_cast<uint32_t>(s[off + 2]) << 16) | (static_cast<uint32_t>(s[off + 3]) << 24);
}

void test_normalize_key() {
    using osaka::assets::normalize_key;
    struct Case {
        const char* in;
        const char* expected;
    };
    const Case cases[] = {
        {"model/osaka/osaka.hgm", "OSAKA"},
        {"model\\japanet\\tsu_hanTV.hgm", "TSU_HANTV"},
        {"whiteTex.TGA", "WHITETEX"},
        {"clipper/clipper_640_640.bmp", "CLIPPER_640_640"},
        {"sound/ed_mix_master.wav", "ED_MIX_MASTER"},
        {"dir/my.dotted.name.hgm", "MY_DOTTED_NAME"},
        {"OSAKA", "OSAKA"},
    };
    for (const auto& c : cases) {
        const std::string got = normalize_key(c.in);
        if (got != c.expected) {
            fail(std::string("normalize_key(\"") + c.in + "\") == \"" + got +
                 "\", expected \"" + c.expected + "\"");
        }
    }
}

void test_xor_buffer_trailing_bytes() {
    using osaka::assets::xor_buffer_in_place;
    // 7 bytes: first 4 XORed with 0x44332211 LE, last 3 untouched (VA 0x00417CD0).
    std::vector<uint8_t> buf = {0x11, 0x22, 0x33, 0x44, 0xAA, 0xBB, 0xCC};
    xor_buffer_in_place(buf, 0x44332211u);
    const std::vector<uint8_t> expected = {0x00, 0x00, 0x00, 0x00, 0xAA, 0xBB, 0xCC};
    if (buf != expected) {
        fail("xor_buffer_in_place did not preserve trailing non-word bytes");
    }
    // Round-trip
    xor_buffer_in_place(buf, 0x44332211u);
    const std::vector<uint8_t> orig = {0x11, 0x22, 0x33, 0x44, 0xAA, 0xBB, 0xCC};
    if (buf != orig) {
        fail("xor_buffer_in_place round-trip failed");
    }
}

void test_manifest_invariants() {
    const auto archives = osaka::assets::all_archives();
    if (archives.size() != 17u) {
        fail("Expected 17 archives in manifest");
        return;
    }
    size_t total = 0;
    for (const auto& a : archives) {
        uint32_t expected_offset = 0;
        for (size_t i = 0; i < a.entry_count; ++i) {
            if (a.entries[i].offset != expected_offset) {
                fail(std::string("Non-contiguous TOC offset in ") + a.id + " at entry " +
                     a.entries[i].key);
            }
            expected_offset += a.entries[i].size;
        }
        total += a.entry_count;
    }
    if (total != 509u) {
        fail("Expected 509 total TOC entries across 17 archives, got " + std::to_string(total));
    }
    if (osaka::assets::find_archive("MODEL00") == nullptr ||
        osaka::assets::find_archive("sound/sound01.bin") == nullptr) {
        fail("find_archive lookup failed");
    }
}

bool validate_wav(std::span<const uint8_t> data, const std::string& label) {
    if (data.size() < 44) {
        fail(label + ": WAV too small");
        return false;
    }
    if (std::memcmp(data.data(), "RIFF", 4) != 0 ||
        std::memcmp(data.data() + 8, "WAVE", 4) != 0) {
        fail(label + ": missing RIFF/WAVE signature");
        return false;
    }
    // Confirm a "fmt " chunk exists within the WAV header area.
    if (std::memcmp(data.data() + 12, "fmt ", 4) != 0) {
        fail(label + ": missing fmt chunk after WAVE");
        return false;
    }
    return true;
}

bool validate_bmp(std::span<const uint8_t> data, const std::string& key, const std::string& label) {
    if (data.size() < 54) {
        fail(label + ": BMP too small");
        return false;
    }
    if (data[0] != 'B' || data[1] != 'M') {
        fail(label + ": missing BM signature");
        return false;
    }
    const uint32_t width = read_le32(data, 18);
    const int32_t height_raw = static_cast<int32_t>(read_le32(data, 22));
    const uint32_t height = static_cast<uint32_t>(height_raw < 0 ? -height_raw : height_raw);
    uint32_t expected_dim = 0;
    if (key == "CLIPPER_640_640") {
        expected_dim = 640;
    } else if (key == "CLIPPER_800_800") {
        expected_dim = 800;
    } else if (key == "CLIPPER_1200_1200") {
        expected_dim = 1200;
    }
    if (expected_dim != 0 && (width != expected_dim || height != expected_dim)) {
        fail(label + ": unexpected BMP dimensions " + std::to_string(width) + "x" +
             std::to_string(height));
        return false;
    }
    return true;
}

bool validate_tga(std::span<const uint8_t> data, const std::string& label) {
    if (data.size() < 18) {
        fail(label + ": TGA too small");
        return false;
    }
    const uint8_t image_type = data[2];
    const uint16_t width = read_le16(data, 12);
    const uint16_t height = read_le16(data, 14);
    const uint8_t bpp = data[16];
    const bool valid_type = (image_type == 2 || image_type == 3 || image_type == 10 || image_type == 11);
    const bool valid_bpp = (bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32);
    if (!valid_type || !valid_bpp || width == 0 || height == 0 || width > 4096 || height > 4096) {
        fail(label + ": invalid TGA header (type=" + std::to_string(image_type) +
             ", w=" + std::to_string(width) + ", h=" + std::to_string(height) +
             ", bpp=" + std::to_string(bpp) + ")");
        return false;
    }
    return true;
}

bool validate_hg_chunks(std::span<const uint8_t> data, const std::string& label) {
    if (data.empty()) {
        fail(label + ": empty Hg chunk stream");
        return false;
    }
    size_t pos = 0;
    size_t chunk_count = 0;
    while (pos < data.size()) {
        if (data.size() - pos < 8) {
            fail(label + ": truncated Hg chunk header at offset " + std::to_string(pos));
            return false;
        }
        const uint32_t chunk_type = read_le32(data, pos);
        const uint32_t chunk_size = read_le32(data, pos + 4);
        if (chunk_size < 8 || static_cast<uint64_t>(pos) + chunk_size > data.size()) {
            fail(label + ": invalid Hg chunk size=" + std::to_string(chunk_size) +
                 " (type=" + std::to_string(chunk_type) + ") at offset " + std::to_string(pos) +
                 " / " + std::to_string(data.size()));
            return false;
        }
        // Known chunk types in Hg_ParseChunkStream (VA 0x0045EDE0): 0..4, 7..11 (and <= 31 bitmask)
        if (chunk_type > 15u) {
            fail(label + ": unexpected Hg chunk type=" + std::to_string(chunk_type) +
                 " at offset " + std::to_string(pos));
            return false;
        }
        pos += chunk_size;
        ++chunk_count;
    }
    if (chunk_count == 0) {
        fail(label + ": zero chunks parsed");
        return false;
    }
    return true;
}

void test_all_archives_on_disk(const fs::path& data_dir) {
    size_t validated_models = 0;
    size_t validated_anims = 0;
    size_t validated_clippers = 0;
    size_t validated_wavs = 0;
    size_t validated_tgas = 0;

    for (const auto& desc : osaka::assets::all_archives()) {
        osaka::assets::BinArchive archive;
        std::string err;
        if (!archive.load(data_dir, desc, &err)) {
            fail(err);
            continue;
        }

        // Verify 100% byte coverage.
        const auto& last = desc.entries[desc.entry_count - 1];
        if (archive.raw_size() != static_cast<size_t>(last.offset) + last.size) {
            fail(std::string(desc.id) + ": TOC end does not match file size");
        }

        for (size_t i = 0; i < desc.entry_count; ++i) {
            const auto& entry = desc.entries[i];
            const auto payload = archive.entry_bytes(i);
            const std::string label = std::string(desc.id) + "/" + entry.key;

            switch (desc.kind) {
            case osaka::assets::ArchiveKind::Model:
                if (validate_hg_chunks(payload, label)) {
                    ++validated_models;
                }
                break;
            case osaka::assets::ArchiveKind::Animation:
                if (validate_hg_chunks(payload, label)) {
                    ++validated_anims;
                }
                break;
            case osaka::assets::ArchiveKind::Clipper:
                if (validate_bmp(payload, entry.key, label)) {
                    ++validated_clippers;
                }
                break;
            case osaka::assets::ArchiveKind::Sound:
                if (validate_wav(payload, label)) {
                    ++validated_wavs;
                }
                break;
            case osaka::assets::ArchiveKind::Texture:
                if (validate_tga(payload, label)) {
                    ++validated_tgas;
                }
                break;
            }
        }

        // Spot-check TGA v2 footer integrity on odd-sized texture archives (% 4 == 3).
        if (std::string_view(desc.id) == "texture00" ||
            std::string_view(desc.id) == "texture01" ||
            std::string_view(desc.id) == "texture03") {
            const auto last_payload = archive.entry_bytes(desc.entry_count - 1);
            constexpr const char kTgaFooter[] = "TRUEVISION-XFILE.";
            constexpr size_t kFooterLen = 18; // including trailing NUL
            if (last_payload.size() < kFooterLen ||
                std::memcmp(last_payload.data() + last_payload.size() - kFooterLen,
                            kTgaFooter,
                            kFooterLen) != 0) {
                fail(std::string(desc.id) + ": trailing TGA v2 footer corrupted (XOR tail mismatch)");
            }
        }
    }

    // Spot-check path-based lookup normalization against real archives.
    {
        osaka::assets::BinArchive model04;
        if (model04.load(data_dir, *osaka::assets::find_archive("model04"))) {
            if (model04.find("model/osaka/osaka.hgm").empty()) {
                fail("Failed path lookup for model/osaka/osaka.hgm");
            }
        }
        osaka::assets::BinArchive tex00;
        if (tex00.load(data_dir, *osaka::assets::find_archive("texture00"))) {
            if (tex00.find("whiteTex.TGA").empty()) {
                fail("Failed path lookup for whiteTex.TGA");
            }
        }
    }

    std::printf("[ok] Validated %zu .hgm, %zu .hga, %zu .bmp, %zu .wav, %zu .tga (total=%zu)\n",
                validated_models,
                validated_anims,
                validated_clippers,
                validated_wavs,
                validated_tgas,
                validated_models + validated_anims + validated_clippers + validated_wavs +
                    validated_tgas);

    if (validated_models != 44u || validated_anims != 185u || validated_clippers != 3u ||
        validated_wavs != 25u || validated_tgas != 252u) {
        fail("Validated asset counts did not match expected 44/185/3/25/252");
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

    test_normalize_key();
    test_xor_buffer_trailing_bytes();
    test_manifest_invariants();

    if (!data_dir.empty()) {
        if (fs::exists(data_dir)) {
            test_all_archives_on_disk(data_dir);
        } else {
            std::printf("[skip] Data directory not found (%s); skipping asset integration checks.\n",
                        data_dir.string().c_str());
        }
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAILED] %d assertion(s) failed.\n", g_failures);
        return 1;
    }
    return 0;
}
