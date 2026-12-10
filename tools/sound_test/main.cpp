// tools/sound_test - CLI and interactive audio validation tool for Osaka Simulator (Phase 5).
// Reads strictly read-only from --data-dir (default: "Osaka Simulator FINAL").

#include "audio/sound_manager.h"
#include "platform/config.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace fs = std::filesystem;

namespace {

void print_usage(const char* argv0) {
    std::printf(
        "Usage: %s [options]\n"
        "  --data-dir <dir>   Read-only game directory (default: \"Osaka Simulator FINAL\")\n"
        "  --list             List all 25 cataloged WAV sounds and exit\n"
        "  --play <id>        Play a single sound by logical ID (or index 0..24) and exit\n"
        "  --loop             Loop playback (with --play; Ctrl+C to stop)\n"
        "  --null-audio       Use headless Null mixer backend (no audio device)\n"
        "  --help             Show this help message\n",
        argv0);
}

void print_catalog() {
    const auto cat = osaka::audio::sound_catalog();
    std::printf("=== Osaka Simulator Audio Catalog (%zu entries) ===\n", cat.size());
    for (size_t i = 0; i < cat.size(); ++i) {
        std::printf("  %2zu: %-16s  %-8s  %s\n",
                    i,
                    cat[i].logical_id,
                    cat[i].archive_id,
                    cat[i].archive_path);
    }
}

std::string resolve_id_or_index(std::string_view token) {
    const auto cat = osaka::audio::sound_catalog();
    bool all_digits = !token.empty();
    for (char c : token) {
        if (c < '0' || c > '9') {
            all_digits = false;
            break;
        }
    }
    if (all_digits) {
        const size_t idx = static_cast<size_t>(std::strtoul(std::string(token).c_str(), nullptr, 10));
        if (idx < cat.size()) {
            return cat[idx].logical_id;
        }
    }
    return std::string(token);
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path data_dir = "Osaka Simulator FINAL";
    std::string play_arg;
    bool list_only = false;
    bool loop_flag = false;
    bool null_audio = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        }
        if (arg == "--list") {
            list_only = true;
        } else if (arg == "--loop") {
            loop_flag = true;
        } else if (arg == "--null-audio") {
            null_audio = true;
        } else if (arg == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (arg == "--play" && i + 1 < argc) {
            play_arg = argv[++i];
        } else {
            std::fprintf(stderr, "[error] Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (list_only) {
        print_catalog();
        return 0;
    }

    osaka::platform::AppConfig cfg = osaka::platform::AppConfig::defaults();
    std::string err;
    const fs::path cfg_path = data_dir / "tsu_han.cfg";
    if (fs::exists(cfg_path)) {
        osaka::platform::load_cfg_file(cfg_path, cfg, nullptr);
    }

    osaka::audio::SoundManager audio;
    const auto backend = null_audio ? osaka::audio::AudioBackend::Null
                                    : osaka::audio::AudioBackend::Sdl2;
    if (!audio.init(data_dir, cfg, backend, &err)) {
        std::fprintf(stderr, "[error] SoundManager::init failed: %s\n", err.c_str());
        return 1;
    }

    std::printf("[sound_test] Loaded %zu SFX from sound00.bin | SoundMode=%d | Backend=%s\n",
                audio.loaded_sfx_count(),
                audio.is_enabled() ? 1 : 0,
                audio.is_device_open() ? "SDL2" : "Null");

    if (!play_arg.empty()) {
        const std::string id = resolve_id_or_index(play_arg);
        if (!audio.is_enabled()) {
            audio.set_enabled(true);
        }
        const uint32_t handle = audio.play(id, 1.0f, loop_flag);
        if (handle == 0u) {
            std::fprintf(stderr, "[error] Failed to play sound '%s'\n", id.c_str());
            return 1;
        }
        const auto* clip = audio.find_clip(id);
        std::printf("[sound_test] Playing '%s' (%.2fs, loop=%s)...\n",
                    id.c_str(),
                    clip ? clip->duration_seconds() : 0.0,
                    loop_flag ? "on" : "off");
        if (null_audio) {
            float scratch[2048];
            audio.mix_frames(scratch, 1024);
        } else {
            while (audio.active_voice_count() > 0u) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
        return 0;
    }

    print_catalog();
    std::printf("\nCommands: <0..24 or id> [loop] | m (toggle SoundMode) | s (stop all) | v <0..1> | q (quit)\n");
    std::string line;
    while (std::printf("> "), std::fflush(stdout), std::getline(std::cin, line)) {
        if (line.empty()) {
            continue;
        }
        if (line == "q" || line == "quit" || line == "exit") {
            break;
        }
        if (line == "s" || line == "stop") {
            audio.stop_all();
            std::printf("[sound_test] Stopped all voices.\n");
            continue;
        }
        if (line == "m" || line == "mute") {
            audio.set_enabled(!audio.is_enabled());
            std::printf("[sound_test] SoundMode = %s\n", audio.is_enabled() ? "ON (1)" : "OFF (0)");
            continue;
        }
        if (line == "l" || line == "list") {
            print_catalog();
            continue;
        }
        if (line.rfind("v ", 0) == 0) {
            const float vol = std::strtof(line.c_str() + 2, nullptr);
            audio.set_master_volume(vol);
            std::printf("[sound_test] Master volume = %.2f\n", audio.master_volume());
            continue;
        }

        const bool req_loop = (line.find(" loop") != std::string::npos);
        const std::string token = line.substr(0, line.find(' '));
        const std::string id = resolve_id_or_index(token);
        const uint32_t h = audio.play(id, 1.0f, req_loop);
        if (h == 0u) {
            std::printf("[sound_test] Not played (disabled=%d or unknown id '%s')\n",
                        audio.is_enabled() ? 0 : 1,
                        id.c_str());
        } else {
            std::printf("[sound_test] Voice #%u started: '%s' (active=%zu, loop=%s)\n",
                        h,
                        id.c_str(),
                        audio.active_voice_count(),
                        req_loop ? "on" : "off");
        }
    }

    return 0;
}
