#include "ui/screen_saver.h"

#include "hg/hg_loader.h"

#include <algorithm>
#include <cmath>

namespace osaka::ui {

bool ScreenSaverController::init(const osaka::assets::BinArchive& model02,
                                 const osaka::assets::BinArchive& animation02,
                                 std::string* error_out) {
    const auto mbytes = model02.find("SCREENSAVER");
    const auto abytes = animation02.find("SCREENSAVER");
    if (mbytes.empty() || abytes.empty()) {
        if (error_out) {
            *error_out = "Missing SCREENSAVER.hgm or SCREENSAVER.hga";
        }
        return false;
    }

    osaka::hg::HgFile model;
    if (!osaka::hg::parse_hg_stream(mbytes, model, 0xFFFFFFFFu, error_out) ||
        !osaka::hg::parse_hg_stream(abytes, anim_, 0xFFFFFFFFu, error_out)) {
        return false;
    }
    scene_.init_from_file(std::move(model));
    scene_.update_world_matrices();
    idle_timer_sec_ = 0.0f;
    anim_frame_ = 0.0f;
    active_ = false;
    return true;
}

void ScreenSaverController::notify_activity() {
    idle_timer_sec_ = 0.0f;
    active_ = false;
}

void ScreenSaverController::update(float dt_seconds) {
    const float dt = std::clamp(dt_seconds, 0.0f, 0.1f);
    idle_timer_sec_ += dt;
    if (!active_ && idle_timer_sec_ >= idle_timeout_sec_) {
        active_ = true;
        anim_frame_ = 0.0f;
    }
    if (active_) {
        anim_frame_ += dt * 30.0f;
        scene_.reset_to_rest_pose();
        scene_.apply_animation(anim_, anim_frame_, true);
        scene_.update_world_matrices();
    }
}

bool TvHudController::init(const osaka::assets::BinArchive& model01,
                           const osaka::assets::BinArchive& animation01,
                           std::string* error_out) {
    const auto tv_m = model01.find("TVANIMATETEXTURE");
    const auto tv_a = animation01.find("TVANIMATETEXTURE");
    const auto dial_m = model01.find("MONEYDIAL");
    if (tv_m.empty() || tv_a.empty() || dial_m.empty()) {
        if (error_out) {
            *error_out = "Missing TVANIMATETEXTURE or MONEYDIAL assets";
        }
        return false;
    }

    osaka::hg::HgFile tv_file;
    osaka::hg::HgFile dial_file;
    if (!osaka::hg::parse_hg_stream(tv_m, tv_file, 0xFFFFFFFFu, error_out) ||
        !osaka::hg::parse_hg_stream(tv_a, tv_anim_, 0xFFFFFFFFu, error_out) ||
        !osaka::hg::parse_hg_stream(dial_m, dial_file, 0xFFFFFFFFu, error_out)) {
        return false;
    }
    tv_scene_.init_from_file(std::move(tv_file));
    tv_scene_.update_world_matrices();
    dial_scene_.init_from_file(std::move(dial_file));
    dial_scene_.update_world_matrices();
    tv_frame_ = 0.0f;
    return true;
}

void TvHudController::update(float dt_seconds) {
    const float dt = std::clamp(dt_seconds, 0.0f, 0.1f);
    tv_frame_ += dt * 30.0f;
    tv_scene_.reset_to_rest_pose();
    tv_scene_.apply_animation(tv_anim_, tv_frame_, true);
    tv_scene_.update_world_matrices();
}

void TvHudController::set_money_value(int32_t yen) {
    money_value_ = std::clamp(yen, 0, 99999999);
}

int32_t TvHudController::dial_digit(int place) const {
    if (place < 0 || place > 7) {
        return 0;
    }
    int32_t div = 1;
    for (int i = 0; i < place; ++i) {
        div *= 10;
    }
    return (money_value_ / div) % 10;
}

} // namespace osaka::ui
