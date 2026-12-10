#include "game/ending_sequence.h"

#include "hg/hg_loader.h"
#include "platform/save_data.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace fs = std::filesystem;

namespace osaka::game {

namespace {

float compute_duration_frames(const osaka::hg::HgFile& anim) {
    float max_dur = 0.0f;
    for (const auto& c : anim.anim_curves) {
        max_dur = std::max(max_dur, c.total_duration());
    }
    return max_dur;
}

fs::path normalize_abs(const fs::path& p) {
    std::error_code ec;
    fs::path canonical_p = fs::weakly_canonical(p, ec);
    if (!ec) {
        return canonical_p;
    }
    return fs::absolute(p, ec).lexically_normal();
}

} // namespace

// -----------------------------------------------------------------------------
// RoomTimeController (VA 0x0045B5F0)
// -----------------------------------------------------------------------------

TimeOfDay RoomTimeController::classify_hour(int hour_24h) {
    const int h = ((hour_24h % 24) + 24) % 24;
    if (h >= 7 && h < 16) {
        return TimeOfDay::Day;
    }
    if (h >= 16 && h < 18) {
        return TimeOfDay::Evening;
    }
    return TimeOfDay::Night;
}

void RoomTimeController::set_hour(int hour_24h) {
    current_ = classify_hour(hour_24h);
}

void RoomTimeController::update_from_system_clock() {
    const std::time_t now = std::time(nullptr);
    std::tm local_tm{};
#if defined(_WIN32)
    localtime_s(&local_tm, &now);
#else
    localtime_r(&now, &local_tm);
#endif
    set_hour(local_tm.tm_hour);
}

void RoomTimeController::apply_to_room(osaka::render::HgSceneState& room_scene) const {
    const bool is_day = (current_ == TimeOfDay::Day);
    const bool is_evening = (current_ == TimeOfDay::Evening);
    const bool is_night = (current_ == TimeOfDay::Night);

    room_scene.set_node_visible_override("skyCilinderDay", is_day);
    room_scene.set_node_visible_override("room_mado1_Day", is_day);
    room_scene.set_node_visible_override("skyCilinderEvening", is_evening);
    room_scene.set_node_visible_override("room_mado2_evening", is_evening);
    room_scene.set_node_visible_override("skyCilinderNight", is_night);
    room_scene.set_node_visible_override("room_mado0_Night", is_night);
}

const char* RoomTimeController::label() const {
    switch (current_) {
        case TimeOfDay::Day:
            return "DAY";
        case TimeOfDay::Evening:
            return "EVENING";
        case TimeOfDay::Night:
            return "NIGHT";
    }
    return "DAY";
}

// -----------------------------------------------------------------------------
// EndingSequence (VA 0x0041B4F0 / 0x0041D150)
// -----------------------------------------------------------------------------

bool EndingSequence::init(const osaka::assets::BinArchive& model03,
                          const osaka::assets::BinArchive& animation03,
                          std::string* error_out) {
    const auto endroll_bytes = model03.find("ENDROLL");
    const auto smoke_bytes = model03.find("SMOKE");
    const auto anim_bytes = animation03.find("ENDROLL");
    if (endroll_bytes.empty() || smoke_bytes.empty() || anim_bytes.empty()) {
        if (error_out) {
            *error_out = "Missing ENDROLL/SMOKE assets in model03.bin or animation03.bin";
        }
        return false;
    }

    osaka::hg::HgFile endroll_file;
    osaka::hg::HgFile smoke_file;
    if (!osaka::hg::parse_hg_stream(endroll_bytes, endroll_file, 0xFFFFFFFFu, error_out) ||
        !osaka::hg::parse_hg_stream(smoke_bytes, smoke_file, 0xFFFFFFFFu, error_out) ||
        !osaka::hg::parse_hg_stream(anim_bytes, endroll_anim_, 0xFFFFFFFFu, error_out)) {
        return false;
    }

    endroll_scene_.init_from_file(std::move(endroll_file));
    endroll_scene_.update_world_matrices();

    smoke_scene_.init_from_file(std::move(smoke_file));
    smoke_scene_.update_world_matrices();

    anim_duration_frames_ = compute_duration_frames(endroll_anim_);
    const float anim_sec = anim_duration_frames_ / kAnimFps;
    total_duration_sec_ = std::max(kDefaultEndingDurationSec, anim_sec);

    initialized_ = true;
    active_ = false;
    completed_ = false;
    elapsed_sec_ = 0.0f;
    anim_frame_ = 0.0f;
    return true;
}

void EndingSequence::apply_gpu_texture_overrides(osaka::render::HgGpuModel& endroll_gpu) {
    // Matches Ending_Ctor (VA 0x0041B4F0): ENDROLL.hgm embeds 47-byte 1x1 dummy_end_*.tga
    // placeholders that must be replaced at runtime with the real texture03.bin assets.
    endroll_gpu.clear_texture_overrides();
    endroll_gpu.set_texture_override("dummy_end_congratulations", "end_congratulations.tga");
    endroll_gpu.set_texture_override("dummy_end_gradation", "end_gradation.tga");
    endroll_gpu.set_texture_override("dummy_end_staff1", "end_staff1.tga");
    endroll_gpu.set_texture_override("dummy_end_staff2", "end_staff2.tga");
}

osaka::render::Mat4 EndingSequence::compute_ui_view_proj(int viewport_w, int viewport_h) {
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    return osaka::render::mat4_ortho_ui_gl(w * 100.0f, h * 100.0f);
}

osaka::render::Mat4 EndingSequence::compute_root_matrix(int viewport_w, int viewport_h) {
    const float w = static_cast<float>(std::max(1, viewport_w));
    const float h = static_cast<float>(std::max(1, viewport_h));
    const float ui_scale = std::min(w / 640.0f, h / 480.0f);
    const float s = ((ui_scale > 1e-4f) ? ui_scale : 1.0f) * 100.0f;
    const float tr[3] = {0.0f, 0.0f, 0.0f};
    const float rot[3] = {0.0f, 0.0f, 0.0f};
    const float sc[3] = {s, s, s};
    return osaka::render::mat4_hg_trs(tr, rot, sc);
}

bool EndingSequence::start(osaka::audio::SoundManager* audio, std::string* error_out) {
    if (!initialized_) {
        if (error_out) {
            *error_out = "EndingSequence not initialized";
        }
        return false;
    }

    if (audio) {
        audio->stop_all();
        if (!audio->is_ending_loaded()) {
            audio->load_ending_track(error_out);
        }
        audio->play_ending(1.0f, false);
    }

    active_ = true;
    completed_ = false;
    elapsed_sec_ = 0.0f;
    anim_frame_ = 0.0f;

    endroll_scene_.reset_to_rest_pose();
    endroll_scene_.apply_animation(endroll_anim_, 0.0f, false);
    endroll_scene_.update_world_matrices();
    smoke_scene_.update_world_matrices();
    return true;
}

void EndingSequence::update(float dt_seconds, osaka::audio::SoundManager* audio) {
    if (!active_ || dt_seconds <= 0.0f) {
        return;
    }

    elapsed_sec_ += dt_seconds;
    anim_frame_ += dt_seconds * kAnimFps;

    const float clamped_frame =
        (anim_duration_frames_ > 0.0f) ? std::min(anim_frame_, anim_duration_frames_) : anim_frame_;

    endroll_scene_.reset_to_rest_pose();
    endroll_scene_.apply_animation(endroll_anim_, clamped_frame, false);
    endroll_scene_.update_world_matrices();
    smoke_scene_.update_world_matrices();

    if (elapsed_sec_ >= total_duration_sec_) {
        completed_ = true;
        stop(audio);
    }
}

void EndingSequence::stop(osaka::audio::SoundManager* audio) {
    if (audio) {
        audio->unload_ending_track();
    }
    active_ = false;
}

// -----------------------------------------------------------------------------
// Path guard + GameSession
// -----------------------------------------------------------------------------

bool is_path_inside_dir(const fs::path& candidate, const fs::path& forbidden_dir) {
    if (candidate.empty() || forbidden_dir.empty()) {
        return false;
    }
    const fs::path cand = normalize_abs(candidate);
    const fs::path forb = normalize_abs(forbidden_dir);

    auto c_it = cand.begin();
    auto f_it = forb.begin();
    for (; f_it != forb.end(); ++f_it, ++c_it) {
        if (c_it == cand.end() || *c_it != *f_it) {
            return false;
        }
    }
    return true;
}

GameSession::GameSession() : rng_(0x05A4A123u) {}

bool GameSession::init(const osaka::assets::BinArchive& model01,
                       const osaka::assets::BinArchive& model03,
                       const osaka::assets::BinArchive& model04,
                       const osaka::assets::BinArchive& anim00,
                       const osaka::assets::BinArchive& anim01,
                       const osaka::assets::BinArchive& anim03,
                       std::string* error_out) {
    if (!osaka_.init(model04, anim00, error_out)) {
        return false;
    }
    if (!shop_.init(model01, anim01, error_out)) {
        return false;
    }
    if (!ending_.init(model03, anim03, error_out)) {
        return false;
    }
    room_time_.update_from_system_clock();
    return true;
}

bool GameSession::load_config(const fs::path& data_dir,
                              const fs::path& save_dir,
                              osaka::platform::AppConfig& out_cfg,
                              std::string* error_out) {
    out_cfg = osaka::platform::AppConfig::defaults();
    const fs::path user_cfg = save_dir.empty() ? fs::path{} : (save_dir / "tsu_han.cfg");
    const fs::path orig_cfg = data_dir / "tsu_han.cfg";

    if (!user_cfg.empty() && fs::exists(user_cfg)) {
        return osaka::platform::load_cfg_file(user_cfg, out_cfg, error_out);
    }
    if (!orig_cfg.empty() && fs::exists(orig_cfg)) {
        return osaka::platform::load_cfg_file(orig_cfg, out_cfg, error_out);
    }
    return true;
}

bool GameSession::save_config(const fs::path& data_dir,
                              const fs::path& save_dir,
                              const osaka::platform::AppConfig& cfg,
                              std::string* error_out) {
    if (save_dir.empty()) {
        if (error_out) {
            *error_out = "Refusing to save config: save_dir is empty";
        }
        return false;
    }
    if (is_path_inside_dir(save_dir, data_dir)) {
        if (error_out) {
            *error_out = "Refusing to write tsu_han.cfg inside read-only data_dir";
        }
        return false;
    }
    std::error_code ec;
    fs::create_directories(save_dir, ec);
    if (ec) {
        if (error_out) {
            *error_out = "Failed to create save_dir: " + ec.message();
        }
        return false;
    }
    return osaka::platform::save_cfg_file(save_dir / "tsu_han.cfg", cfg, error_out);
}

bool GameSession::load_progress(const fs::path& data_dir,
                                const fs::path& save_dir,
                                const osaka::platform::AppConfig& cfg,
                                osaka::engine::RoomCamera* camera,
                                std::string* error_out) {
    if (cfg.clear_mode != 0) {
        inventory_.reset_new_game();
        osaka_.sync_with_inventory(inventory_);
        return true;
    }

    osaka::platform::SaveData save{};
    const fs::path user_dat = save_dir.empty() ? fs::path{} : (save_dir / "tsu_han.dat");
    const fs::path orig_dat = data_dir / "tsu_han.dat";

    if (!user_dat.empty() && fs::exists(user_dat)) {
        if (!osaka::platform::load_dat_file(user_dat, save, error_out)) {
            return false;
        }
        inventory_.load_from_save(save);
        if (camera) {
            camera->load_from_save(save);
        }
        osaka_.sync_with_inventory(inventory_);
        return true;
    }

    if (fs::exists(orig_dat)) {
        if (!osaka::platform::load_dat_file(orig_dat, save, error_out)) {
            return false;
        }
        inventory_.load_from_save(save);
        if (camera) {
            camera->load_from_save(save);
        }
        osaka_.sync_with_inventory(inventory_);
        return true;
    }

    inventory_.reset_new_game();
    osaka_.sync_with_inventory(inventory_);
    return true;
}

bool GameSession::save_progress(const fs::path& data_dir,
                                const fs::path& save_dir,
                                const osaka::engine::RoomCamera* camera,
                                std::string* error_out) const {
    if (save_dir.empty()) {
        if (error_out) {
            *error_out = "Refusing to save: save_dir is empty";
        }
        return false;
    }
    if (is_path_inside_dir(save_dir, data_dir)) {
        if (error_out) {
            *error_out = "Refusing to write tsu_han.dat inside read-only data_dir";
        }
        return false;
    }

    std::error_code ec;
    fs::create_directories(save_dir, ec);
    if (ec) {
        if (error_out) {
            *error_out = "Failed to create save_dir: " + ec.message();
        }
        return false;
    }

    osaka::platform::SaveData save{};
    inventory_.store_to_save(save);
    if (camera) {
        camera->store_to_save(save);
    }

    const fs::path out_path = save_dir / "tsu_han.dat";
    return osaka::platform::save_dat_file(out_path, save, error_out);
}

void GameSession::update(float dt_seconds,
                         osaka::render::HgSceneState& room_scene,
                         osaka::audio::SoundManager* audio) {
    if (ending_.is_active()) {
        ending_.update(dt_seconds, audio);
        return;
    }

    shop_.update(dt_seconds, inventory_, rng_, audio);
    if (shop_.consume_ending_requested()) {
        // Dismiss TSU_HANTV cleanly before launching the Ending sequence so returning to
        // the room afterward never leaves a stale RollingMoney overlay active.
        shop_.dismiss_broadcast(nullptr);
        ending_.start(audio, nullptr);
        return;
    }

    // Matches TsuHanTV_Update (VA 0x00425AD0): Osaka pauses autonomous routines during broadcasts.
    if (!shop_.is_active()) {
        osaka_.update(dt_seconds, inventory_, rng_, audio);
        const int32_t earned = osaka_.consume_earned_money();
        if (earned > 0) {
            inventory_.add_money(earned);
        }
    }

    room_time_.apply_to_room(room_scene);
}

bool GameSession::trigger_shop_broadcast(osaka::audio::SoundManager* audio) {
    if (ending_.is_active() || shop_.is_active()) {
        return false;
    }
    const ItemDef* offer = inventory_.pick_next_shop_offer(rng_);
    if (!offer) {
        return false;
    }
    return shop_.start_broadcast(offer, inventory_.money(), audio);
}

} // namespace osaka::game
