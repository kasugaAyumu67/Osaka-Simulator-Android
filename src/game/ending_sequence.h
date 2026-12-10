#pragma once

// Ending sequence (ENDROLL.hgm + ENDROLL.hga + SMOKE.hgm + ed_mix_master.wav),
// Room day/evening/night clock, and top-level GameSession orchestrator.
// Reversed from Ending_Ctor (VA 0x0041B4F0), Ending_Update (VA 0x0041D150),
// and Room_UpdateTimeOfDay (VA 0x0045B5F0).

#include "assets/bin_archive.h"
#include "audio/sound_manager.h"
#include "engine/camera.h"
#include "game/item_catalog.h"
#include "game/osaka_fsm.h"
#include "game/tsuhan_tv.h"
#include "hg/hg_types.h"
#include "platform/config.h"
#include "render/hg_renderer.h"

#include <cstdint>
#include <filesystem>
#include <random>
#include <string>

namespace osaka::game {

enum class TimeOfDay : uint8_t {
    Day = 0,
    Evening = 1,
    Night = 2,
};

// Matches Room_UpdateTimeOfDay (VA 0x0045B5F0):
// 07:00..15:59 -> Day, 16:00..17:59 -> Evening, 18:00..06:59 -> Night.
class RoomTimeController {
public:
    static TimeOfDay classify_hour(int hour_24h);

    void set_hour(int hour_24h);
    void set_time_of_day(TimeOfDay tod) { current_ = tod; }
    void update_from_system_clock();

    void apply_to_room(osaka::render::HgSceneState& room_scene) const;

    TimeOfDay current() const { return current_; }
    const char* label() const;

private:
    TimeOfDay current_ = TimeOfDay::Day;
};

class EndingSequence {
public:
    static constexpr float kDefaultEndingDurationSec = 131.50f; // ed_mix_master.wav duration
    static constexpr float kAnimFps = 60.0f; // MotionPlayer (VA 0x00402170): 8600f / 60 = 143.3s

    bool init(const osaka::assets::BinArchive& model03,
              const osaka::assets::BinArchive& animation03,
              std::string* error_out = nullptr);

    // Replaces ENDROLL.hgm's 1x1 dummy_end_*.tga placeholders with real texture03.bin textures
    // matching Ending_Ctor (VA 0x0041B4F0).
    static void apply_gpu_texture_overrides(osaka::render::HgGpuModel& endroll_gpu);

    // Orthographic cameraIndi projection & root scaling for ENDROLL.hgm (VA 0x0041B4F0).
    static osaka::render::Mat4 compute_ui_view_proj(int viewport_w, int viewport_h);
    static osaka::render::Mat4 compute_root_matrix(int viewport_w, int viewport_h);

    // Starts playback of ENDROLL.hga + ed_mix_master.wav (VA 0x0041B4F0).
    bool start(osaka::audio::SoundManager* audio = nullptr, std::string* error_out = nullptr);

    // Advances the ending credits & smoke animation; stops automatically upon completion.
    void update(float dt_seconds, osaka::audio::SoundManager* audio = nullptr);

    // Stops playback and frees ed_mix_master.wav (Sound_UnloadEndingTrack VA 0x00458120).
    void stop(osaka::audio::SoundManager* audio = nullptr);

    bool is_initialized() const { return initialized_; }
    bool is_active() const { return active_; }
    bool is_completed() const { return completed_; }
    float elapsed_seconds() const { return elapsed_sec_; }
    float total_duration_seconds() const { return total_duration_sec_; }
    float anim_frame() const { return anim_frame_; }

    const osaka::render::HgSceneState& endroll_scene() const { return endroll_scene_; }
    osaka::render::HgSceneState& endroll_scene() { return endroll_scene_; }
    const osaka::render::HgSceneState& smoke_scene() const { return smoke_scene_; }
    osaka::render::HgSceneState& smoke_scene() { return smoke_scene_; }

private:
    osaka::render::HgSceneState endroll_scene_;
    osaka::render::HgSceneState smoke_scene_;
    osaka::hg::HgFile endroll_anim_;
    float anim_duration_frames_ = 0.0f;
    float total_duration_sec_ = kDefaultEndingDurationSec;

    bool initialized_ = false;
    bool active_ = false;
    bool completed_ = false;
    float elapsed_sec_ = 0.0f;
    float anim_frame_ = 0.0f;
};

// Returns true if `candidate` resolves to `forbidden_dir` or any path beneath it.
// Enforces the project's strict read-only rule on "Osaka Simulator FINAL/".
bool is_path_inside_dir(const std::filesystem::path& candidate,
                        const std::filesystem::path& forbidden_dir);

class GameSession {
public:
    GameSession();

    bool init(const osaka::assets::BinArchive& model01,
              const osaka::assets::BinArchive& model03,
              const osaka::assets::BinArchive& model04,
              const osaka::assets::BinArchive& anim00,
              const osaka::assets::BinArchive& anim01,
              const osaka::assets::BinArchive& anim03,
              std::string* error_out = nullptr);

    // Loads tsu_han.cfg from save_dir/tsu_han.cfg first, falling back read-only to
    // data_dir/tsu_han.cfg, then defaults.
    static bool load_config(const std::filesystem::path& data_dir,
                            const std::filesystem::path& save_dir,
                            osaka::platform::AppConfig& out_cfg,
                            std::string* error_out = nullptr);

    // Persists tsu_han.cfg strictly inside save_dir, refusing any write into data_dir.
    static bool save_config(const std::filesystem::path& data_dir,
                            const std::filesystem::path& save_dir,
                            const osaka::platform::AppConfig& cfg,
                            std::string* error_out = nullptr);

    // Loads tsu_han.dat (respecting cfg.clear_mode == 1 to reset progress).
    // Checks save_dir/tsu_han.dat first, then falls back read-only to data_dir/tsu_han.dat.
    bool load_progress(const std::filesystem::path& data_dir,
                       const std::filesystem::path& save_dir,
                       const osaka::platform::AppConfig& cfg,
                       osaka::engine::RoomCamera* camera = nullptr,
                       std::string* error_out = nullptr);

    // Persists tsu_han.dat strictly inside save_dir, refusing any write into data_dir.
    bool save_progress(const std::filesystem::path& data_dir,
                       const std::filesystem::path& save_dir,
                       const osaka::engine::RoomCamera* camera = nullptr,
                       std::string* error_out = nullptr) const;

    // Advances the entire game tick (Ending OR Shop+Osaka+RoomTime).
    void update(float dt_seconds,
                osaka::render::HgSceneState& room_scene,
                osaka::audio::SoundManager* audio = nullptr);

    // Manually opens a TSU_HANTV offer broadcast if none is active.
    bool trigger_shop_broadcast(osaka::audio::SoundManager* audio = nullptr);

    void seed_rng(uint32_t seed) { rng_.seed(seed); }

    InventoryState& inventory() { return inventory_; }
    const InventoryState& inventory() const { return inventory_; }

    OsakaController& osaka() { return osaka_; }
    const OsakaController& osaka() const { return osaka_; }

    TsuHanTVController& shop() { return shop_; }
    const TsuHanTVController& shop() const { return shop_; }

    EndingSequence& ending() { return ending_; }
    const EndingSequence& ending() const { return ending_; }

    RoomTimeController& room_time() { return room_time_; }
    const RoomTimeController& room_time() const { return room_time_; }

    std::mt19937& rng() { return rng_; }

private:
    InventoryState inventory_;
    OsakaController osaka_;
    TsuHanTVController shop_;
    EndingSequence ending_;
    RoomTimeController room_time_;
    std::mt19937 rng_;
};

} // namespace osaka::game
