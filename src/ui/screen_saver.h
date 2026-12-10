#pragma once

// 3D UI indicators: ScreenSaver (model02/SCREENSAVER.hgm + animation02/SCREENSAVER.hga),
// TVAnimateTexture (model01/TVANIMATETEXTURE.hgm + animation01/TVANIMATETEXTURE.hga),
// and MoneyDial (model01/MONEYDIAL.hgm).

#include "assets/bin_archive.h"
#include "hg/hg_types.h"
#include "render/hg_renderer.h"

#include <cstdint>
#include <string>

namespace osaka::ui {

class ScreenSaverController {
public:
    bool init(const osaka::assets::BinArchive& model02,
              const osaka::assets::BinArchive& animation02,
              std::string* error_out = nullptr);

    void set_idle_timeout(float seconds) { idle_timeout_sec_ = seconds; }
    void notify_activity();
    void update(float dt_seconds);

    bool is_active() const { return active_; }
    float anim_frame() const { return anim_frame_; }
    const osaka::render::HgSceneState& scene_state() const { return scene_; }
    osaka::render::HgSceneState& scene_state() { return scene_; }

private:
    osaka::render::HgSceneState scene_;
    osaka::hg::HgFile anim_;
    float idle_timeout_sec_ = 120.0f;
    float idle_timer_sec_ = 0.0f;
    float anim_frame_ = 0.0f;
    bool active_ = false;
};

class TvHudController {
public:
    bool init(const osaka::assets::BinArchive& model01,
              const osaka::assets::BinArchive& animation01,
              std::string* error_out = nullptr);

    void update(float dt_seconds);
    void set_money_value(int32_t yen);

    int32_t money_value() const { return money_value_; }
    // Extracts decimal digit at place `0..7` (0 = ones digit).
    int32_t dial_digit(int place) const;

    const osaka::render::HgSceneState& tv_scene() const { return tv_scene_; }
    const osaka::render::HgSceneState& money_dial_scene() const { return dial_scene_; }

private:
    osaka::render::HgSceneState tv_scene_;
    osaka::hg::HgFile tv_anim_;
    osaka::render::HgSceneState dial_scene_;
    float tv_frame_ = 0.0f;
    int32_t money_value_ = 0;
};

} // namespace osaka::ui
