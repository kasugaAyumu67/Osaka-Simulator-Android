// tools/bin_extractor — Read-only extractor and inspector for Osaka Simulator .bin archives.
// Never modifies --data-dir; refuses --out-dir inside --data-dir.

#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

void print_usage(const char* argv0) {
    std::printf(
        "Usage: %s [options]\n"
        "  --data-dir <dir>   Read-only game directory (default: \"Osaka Simulator FINAL\")\n"
        "  --out-dir <dir>    Output directory for extracted files (required unless --list)\n"
        "  --archive <id>     Filter to specific archive id or path (repeatable, e.g. model00)\n"
        "  --list             List archive TOC entries without writing files\n"
        "  --help             Show this help message\n",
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

} // namespace

int main(int argc, char* argv[]) {
    fs::path data_dir = "Osaka Simulator FINAL";
    fs::path out_dir;
    bool list_only = false;
    std::vector<std::string> requested_archives;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        }
        if (arg == "--list") {
            list_only = true;
        } else if (arg == "--data-dir") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "[error] Missing argument for --data-dir\n");
                return 1;
            }
            data_dir = argv[++i];
        } else if (arg == "--out-dir") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "[error] Missing argument for --out-dir\n");
                return 1;
            }
            out_dir = argv[++i];
        } else if (arg == "--archive") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "[error] Missing argument for --archive\n");
                return 1;
            }
            requested_archives.emplace_back(argv[++i]);
        } else {
            std::fprintf(stderr, "[error] Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (!list_only && out_dir.empty()) {
        std::fprintf(stderr, "[error] Specify --out-dir <dir> or --list\n");
        print_usage(argv[0]);
        return 1;
    }

    if (!list_only && is_path_within(out_dir, data_dir)) {
        std::fprintf(stderr,
                     "[error] Refusing to write inside read-only --data-dir (%s)\n",
                     data_dir.string().c_str());
        return 1;
    }

    std::vector<const osaka::assets::ArchiveDescriptor*> selected;
    if (requested_archives.empty()) {
        for (const auto& desc : osaka::assets::all_archives()) {
            selected.push_back(&desc);
        }
    } else {
        for (const auto& req : requested_archives) {
            const auto* desc = osaka::assets::find_archive(req);
            if (!desc) {
                std::fprintf(stderr, "[error] Unknown archive: %s\n", req.c_str());
                return 1;
            }
            selected.push_back(desc);
        }
    }

    size_t total_entries = 0;
    uint64_t total_bytes = 0;

    for (const auto* desc : selected) {
        if (list_only) {
            std::printf("[%s] %s (kind=%s, xor=0x%08X, entries=%zu)\n",
                        desc->id,
                        desc->relative_path,
                        osaka::assets::archive_kind_name(desc->kind),
                        desc->xor_key,
                        desc->entry_count);
            for (size_t i = 0; i < desc->entry_count; ++i) {
                const auto& e = desc->entries[i];
                std::printf("  %3zu  off=%8u  size=%8u  %s%s\n",
                            i,
                            e.offset,
                            e.size,
                            e.key,
                            desc->default_extension);
                total_bytes += e.size;
            }
            total_entries += desc->entry_count;
            continue;
        }

        osaka::assets::BinArchive archive;
        std::string err;
        if (!archive.load(data_dir, *desc, &err)) {
            std::fprintf(stderr, "[error] %s\n", err.c_str());
            return 1;
        }

        const fs::path archive_out = out_dir / desc->id;
        std::error_code ec;
        fs::create_directories(archive_out, ec);
        if (ec) {
            std::fprintf(stderr,
                         "[error] Failed to create directory %s: %s\n",
                         archive_out.string().c_str(),
                         ec.message().c_str());
            return 1;
        }

        for (size_t i = 0; i < desc->entry_count; ++i) {
            const auto& e = desc->entries[i];
            const auto payload = archive.entry_bytes(i);
            const fs::path dst = archive_out / (std::string(e.key) + desc->default_extension);
            std::ofstream out(dst, std::ios::binary | std::ios::trunc);
            if (!out) {
                std::fprintf(stderr, "[error] Failed to create %s\n", dst.string().c_str());
                return 1;
            }
            if (!payload.empty()) {
                out.write(reinterpret_cast<const char*>(payload.data()),
                          static_cast<std::streamsize>(payload.size()));
                if (!out) {
                    std::fprintf(stderr, "[error] Failed to write %s\n", dst.string().c_str());
                    return 1;
                }
            }
            total_bytes += payload.size();
        }

        total_entries += desc->entry_count;
        std::printf("[ok] %-12s -> %s (%zu files, %zu bytes)\n",
                    desc->id,
                    archive_out.string().c_str(),
                    desc->entry_count,
                    archive.raw_size());
    }

    std::printf("[done] %s %zu entries (%llu bytes) across %zu archive(s).\n",
                list_only ? "Listed" : "Extracted",
                total_entries,
                static_cast<unsigned long long>(total_bytes),
                selected.size());
    return 0;
}
