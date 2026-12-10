#include "game/osaka_fsm.h"

#include "hg/hg_loader.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace osaka::game {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

// OSAKAWALK04 verified stride: 56.2 world units per 60-frame cycle along local +Z.
constexpr float kWalkStrideUnits = 56.2f;
// Natural room-crossing walking speed (~95 units/sec -> ~3s across the room).
constexpr float kWalkSpeedUnitsPerSec = 95.0f;
constexpr float kWalkTurnRateRadPerSec = 5.5f;
constexpr float kWalkArrivalRadius = 2.5f;
constexpr float kWalkMinDistance = 18.0f;
constexpr float kKotatsuObstacleRadius = 115.0f;

// All animation keys verified verbatim against animation00.bin TOC.
constexpr RoutineDef kOsakaRoutines[] = {
    {"chair",      "chair",      "OSAKACHAIRDOWN00",       "OSAKACHAIR00",       "OSAKACHAIRUP00",       "chair0",       1, 2},
    {"chairRide",  "chair",      "OSAKACHAIRRIDEON00",     "OSAKACHAIRRIDE00",   "OSAKACHAIRRIDEOFF00",  "chair1",       1, 1},
    {"kotatsu",    "kotatsu",    "OSAKAKOTATSUIN00",       "OSAKAKOTATSU00",     "OSAKAKOTATSUOUT00",    nullptr,        1, 2},
    {"watchTV",    "tv",         nullptr,                  "OSAKATVDOWN00",      "OSAKATVUP00",          "chime",        1, 1},
    {"sleep",      nullptr,      "OSAKASLEEPIN00",         "OSAKASLEEP00",       "OSAKASLEEPOUT00",      nullptr,        1, 2},
    {"iceCream",   "iceCream",   "OSAKAEATDOWN00",         "OSAKAICECREAM00",    "OSAKAEATUP00",         nullptr,        1, 2},
    {"milk",       "milk",       "OSAKAEATDOWN00",         "OSAKAMILK00",        "OSAKAEATUP01",         nullptr,        1, 2},
    {"conga",      "conga",      "OSAKACONGAON00",         "OSAKACONGA00",       "OSAKACONGAOFF00",      "conga0",       1, 2},
    {"segway",     "segway",     "OSAKASEGWAYON00",        "OSAKASEGWAY04",      "OSAKASEGWAYOFF02",     nullptr,        1, 1},
    {"senpuki",    "senpuki",    "OSAKASENPUKION00",       "OSAKASENPUKI00",     "OSAKASENPUKIOFF00",    nullptr,        1, 2},
    {"reizouko",   "reizouko",   nullptr,                  "OSAKAREIZOUKOON00",  "OSAKAREIZOUKOON01",    nullptr,        1, 1},
    {"lightSaber", "lightSaber", nullptr,                  "OSAKALIGHTSABER00",  nullptr,                "lightSaber",   1, 2},
    {"teleporter", "teleporter", nullptr,                  "OSAKATELEPORTER00",  nullptr,                "teleporterIn", 1, 1},
    {"door",       "door",       "OSAKADOOROUT00",         "OSAKADOORIN00",      nullptr,                "doorIn",       1, 1},
    {"roll",       nullptr,      nullptr,                  "OSAKAROLL00",        nullptr,                nullptr,        1, 1},
    {"walk",       nullptr,      nullptr,                  "OSAKAWALK04",        nullptr,                nullptr,        1, 1},
    {"stand",      nullptr,      nullptr,                  "OSAKASTAND01",       nullptr,                nullptr,        1, 2},
};

float wrap_pi(float a) {
    while (a > kPi) {
        a -= kTwoPi;
    }
    while (a < -kPi) {
        a += kTwoPi;
    }
    return a;
}

float compute_anim_duration(const osaka::hg::HgFile& anim) {
    float dur = 0.0f;
    for (const auto& c : anim.anim_curves) {
        dur = std::max(dur, c.total_duration());
    }
    return (dur > 0.0f) ? dur : 30.0f;
}

bool is_in_place_routine(std::string_view id) {
    return id == "stand" || id == "lightSaber";
}

// Minimum distance from origin (0,0) to line segment AB.
float segment_dist_to_origin(float ax, float az, float bx, float bz) {
    const float vx = bx - ax;
    const float vz = bz - az;
    const float len2 = vx * vx + vz * vz;
    if (len2 < 1e-4f) {
        return std::hypot(ax, az);
    }
    const float t = std::clamp(-(ax * vx + az * vz) / len2, 0.0f, 1.0f);
    const float px = ax + t * vx;
    const float pz = az + t * vz;
    return std::hypot(px, pz);
}

} // namespace

std::span<const RoutineDef> osaka_routines() {
    return std::span<const RoutineDef>(kOsakaRoutines);
}

bool is_routine_unlocked(const RoutineDef& routine, const InventoryState& inventory) {
    if (routine.required_item != nullptr && !inventory.is_owned(routine.required_item)) {
        return false;
    }
    // Matches FUN_0044E4B0: eating iceCream/milk at the table requires kotatsu + reizouko,
    // so Osaka never kneels at an empty center floor without a kotatsu.
    const std::string_view id(routine.id);
    if (id == "iceCream" || id == "milk") {
        return inventory.is_owned("kotatsu") && inventory.is_owned("reizouko");
    }
    return true;
}

bool OsakaController::init(const osaka::assets::BinArchive& model04,
                           const osaka::assets::BinArchive& anim00,
                           std::string* error_out) {
    anim00_ = &anim00;
    anim_cache_.clear();
    waypoints_.clear();
    waypoint_index_ = 0;
    blend_elapsed_ = 0.0f;
    blend_duration_ = 0.0f;
    pending_earned_money_ = 0;
    use_custom_root_ = false;

    const auto osaka_bytes = model04.find("OSAKA");
    if (osaka_bytes.empty()) {
        if (error_out) {
            *error_out = "OSAKA.hgm not found in model04.bin";
        }
        return false;
    }

    osaka::hg::HgFile osaka_file;
    if (!osaka::hg::parse_hg_stream(osaka_bytes, osaka_file, 0xFFFFFFFFu, error_out)) {
        return false;
    }

    scene_.init_from_file(std::move(osaka_file));
    // Matches Osaka_Init (VA 0x0042E5B7): osakaRoot uniform scale 16.66f,
    // and Osaka_HideAllAccessories (VA 0x0044CA50): all 36 accessories start hidden.
    scene_.set_node_rest_scale("osakaRoot", 16.66f, 16.66f, 16.66f);
    hide_all_accessory_nodes(scene_);
    scene_.update_world_matrices();

    // Preload walk cycle used between furniture routines (Osaka_QueueWalkToPoint VA 0x0044C630).
    walk_anim_ = get_or_load_anim("OSAKAWALK04", &walk_anim_dur_);
    if (walk_anim_ == nullptr) {
        walk_anim_ = get_or_load_anim("OSAKAWALK02", &walk_anim_dur_);
    }

    face_index_ = 1;
    completed_routines_ = 0;
    return start_routine("stand", nullptr, /*immediate=*/true, /*avoid_kotatsu=*/false);
}

const osaka::hg::HgFile* OsakaController::get_or_load_anim(const char* anim_key,
                                                           float* out_duration) {
    if (anim_key == nullptr || anim00_ == nullptr) {
        return nullptr;
    }
    const std::string key(anim_key);
    auto it = anim_cache_.find(key);
    if (it == anim_cache_.end()) {
        const auto bytes = anim00_->find(key);
        if (bytes.empty()) {
            return nullptr;
        }
        osaka::hg::HgFile parsed;
        if (!osaka::hg::parse_hg_stream(bytes, parsed, 0xFFFFFFFFu, nullptr)) {
            return nullptr;
        }
        it = anim_cache_.emplace(key, std::move(parsed)).first;
    }
    if (out_duration != nullptr) {
        *out_duration = compute_anim_duration(it->second);
    }
    return &it->second;
}

bool OsakaController::load_phase_anim(const char* anim_key) {
    float dur = 30.0f;
    const osaka::hg::HgFile* anim = get_or_load_anim(anim_key, &dur);
    if (anim == nullptr) {
        return false;
    }
    current_anim_key_ = anim_key;
    current_anim_ = anim;
    anim_frame_ = 0.0f;
    current_anim_dur_ = dur;
    return true;
}

bool OsakaController::query_anim_root_start(const char* anim_key,
                                            float& out_x,
                                            float& out_z,
                                            float& out_yaw) {
    const osaka::hg::HgFile* anim = get_or_load_anim(anim_key, nullptr);
    if (anim == nullptr) {
        return false;
    }

    out_x = 0.0f;
    out_z = 0.0f;
    out_yaw = 0.0f;

    std::unordered_map<std::string_view, const osaka::hg::HgAnimCurve*> curve_map;
    curve_map.reserve(anim->anim_curves.size());
    for (const auto& c : anim->anim_curves) {
        curve_map.emplace(c.name, &c);
    }

    for (const auto& ch : anim->anim_channels) {
        if (ch.target_name != "osakaRoot") {
            continue;
        }
        const auto cit = curve_map.find(ch.curve_name);
        if (cit == curve_map.end()) {
            continue;
        }
        if (ch.property_id == 0u) {
            out_x = cit->second->evaluate(0.0f);
        } else if (ch.property_id == 2u) {
            out_z = cit->second->evaluate(0.0f);
        } else if (ch.property_id == 4u) {
            out_yaw = cit->second->evaluate(0.0f);
        }
    }
    return true;
}

void OsakaController::plan_walk_waypoints(float target_x, float target_z, bool avoid_kotatsu) {
    waypoints_.clear();
    waypoint_index_ = 0;

    // Route around center kotatsu obstacle (matching Osaka_BuildActionQueue VA 0x00445990
    // perimeter waypoints such as (-150, 100) and (150, -150)).
    const float start_r = std::hypot(cur_x_, cur_z_);
    const float end_r = std::hypot(target_x, target_z);
    if (avoid_kotatsu && start_r > kKotatsuObstacleRadius && end_r > kKotatsuObstacleRadius &&
        segment_dist_to_origin(cur_x_, cur_z_, target_x, target_z) < kKotatsuObstacleRadius) {
        static constexpr Waypoint2D kCorners[4] = {
            {-165.0f,  155.0f},
            { 165.0f,  155.0f},
            {-165.0f, -155.0f},
            { 165.0f, -155.0f},
        };
        int best_idx = -1;
        float best_cost = 1e9f;
        for (int i = 0; i < 4; ++i) {
            const float wx = kCorners[i].x;
            const float wz = kCorners[i].z;
            if (segment_dist_to_origin(cur_x_, cur_z_, wx, wz) < kKotatsuObstacleRadius * 0.85f ||
                segment_dist_to_origin(wx, wz, target_x, target_z) < kKotatsuObstacleRadius * 0.85f) {
                continue;
            }
            const float cost =
                std::hypot(wx - cur_x_, wz - cur_z_) + std::hypot(target_x - wx, target_z - wz);
            if (cost < best_cost) {
                best_cost = cost;
                best_idx = i;
            }
        }
        if (best_idx >= 0) {
            waypoints_.push_back(kCorners[best_idx]);
        }
    }

    waypoints_.push_back({target_x, target_z});
}

void OsakaController::begin_pose_blend(float duration_sec) {
    if (duration_sec <= 0.0f) {
        blend_duration_ = 0.0f;
        blend_elapsed_ = 0.0f;
        return;
    }
    blend_from_pose_ = scene_.capture_pose();
    blend_elapsed_ = 0.0f;
    blend_duration_ = duration_sec;
}

bool OsakaController::enter_target_routine_action(osaka::audio::SoundManager* audio,
                                                  bool snap_pose) {
    if (current_routine_ == nullptr) {
        return false;
    }

    if (!snap_pose) {
        // Matches Osaka_QueueWalkToPoint (VA 0x0044C630): 15-frame (~0.25-0.30s) blend into action.
        begin_pose_blend(0.30f);
    } else {
        blend_duration_ = 0.0f;
        blend_elapsed_ = 0.0f;
    }

    if (current_routine_->enter_anim != nullptr && load_phase_anim(current_routine_->enter_anim)) {
        phase_ = RoutinePhase::Enter;
        if (audio != nullptr && std::string_view(current_routine_->id) == "door") {
            audio->play("doorOut");
        }
    } else if (load_phase_anim(current_routine_->loop_anim)) {
        phase_ = RoutinePhase::Loop;
        if (audio != nullptr && current_routine_->sfx_on_loop != nullptr) {
            audio->play(current_routine_->sfx_on_loop);
        }
    } else {
        return false;
    }

    apply_current_pose();
    return true;
}

void OsakaController::apply_current_pose() {
    if (phase_ == RoutinePhase::Away) {
        return;
    }

    scene_.reset_to_rest_pose();

    if (phase_ == RoutinePhase::WalkTo && walk_anim_ != nullptr) {
        scene_.apply_animation(*walk_anim_, walk_frame_, true);
        // OSAKAWALK04 moves koshi forward +Z locally while translating osakaRoot along -Z
        // to cancel root motion in place. Rotate that cancellation along Osaka's walk_yaw_
        // and place her smoothly at (walk_x_, walk_z_).
        const int root_idx = scene_.find_node("osakaRoot");
        float anim_root_y = 0.0f;
        float anim_root_z = 0.0f;
        if (root_idx >= 0) {
            anim_root_y = scene_.nodes()[static_cast<size_t>(root_idx)].cur_t[1];
            anim_root_z = scene_.nodes()[static_cast<size_t>(root_idx)].cur_t[2];
        }
        const float fwd_x = std::sin(walk_yaw_);
        const float fwd_z = std::cos(walk_yaw_);
        const float rx = walk_x_ + anim_root_z * fwd_x;
        const float rz = walk_z_ + anim_root_z * fwd_z;
        scene_.set_node_current_translation("osakaRoot", rx, anim_root_y, rz);
        scene_.set_node_current_rotation("osakaRoot", 0.0f, walk_yaw_, 0.0f);
    } else if (current_anim_ != nullptr) {
        scene_.apply_animation(*current_anim_, anim_frame_, false);
        if (current_routine_ != nullptr && std::string_view(current_routine_->id) == "segway" &&
            phase_ == RoutinePhase::Loop) {
            // OSAKASEGWAY04 spins in place around (0,0,0); anchor it cleanly atop segwayInit
            // (386.8, 251.8) with +pi/2 yaw offset so there is zero 427-unit teleport from Enter.
            const int root_idx = scene_.find_node("osakaRoot");
            float anim_root_y = 0.0f;
            float anim_root_ry = 0.0f;
            if (root_idx >= 0) {
                anim_root_y = scene_.nodes()[static_cast<size_t>(root_idx)].cur_t[1];
                anim_root_ry = scene_.nodes()[static_cast<size_t>(root_idx)].cur_r[1];
            }
            scene_.set_node_current_translation("osakaRoot", 386.8f, anim_root_y, 251.8f);
            scene_.set_node_current_rotation("osakaRoot", 0.0f, anim_root_ry + (kPi * 0.5f), 0.0f);
        } else if (use_custom_root_) {
            const int root_idx = scene_.find_node("osakaRoot");
            float anim_root_y = 0.0f;
            if (root_idx >= 0) {
                anim_root_y = scene_.nodes()[static_cast<size_t>(root_idx)].cur_t[1];
            }
            scene_.set_node_current_translation("osakaRoot", custom_root_x_, anim_root_y, custom_root_z_);
            scene_.set_node_current_rotation("osakaRoot", 0.0f, custom_root_yaw_, 0.0f);
        }
    }

    if (blend_duration_ > 0.0f && blend_elapsed_ < blend_duration_) {
        const float raw_t = std::clamp(blend_elapsed_ / blend_duration_, 0.0f, 1.0f);
        // Smoothstep easing for natural joint cross-fading.
        const float alpha = raw_t * raw_t * (3.0f - 2.0f * raw_t);
        scene_.blend_from_pose(blend_from_pose_, alpha);
    }

    scene_.update_world_matrices();

    // Track koshi pelvis for maruKage shadow disc at y=1.0f (Osaka_Update VA 0x00445749).
    const auto koshi = scene_.node_world_position("koshi");
    scene_.set_node_current_translation("maruKage", koshi.x, 1.0f, koshi.z);
    scene_.update_world_matrices();
    update_tracked_ground_pose();
}

void OsakaController::update_tracked_ground_pose() {
    const int koshi_idx = scene_.find_node("koshi");
    if (koshi_idx < 0) {
        return;
    }
    const auto& kw = scene_.nodes()[static_cast<size_t>(koshi_idx)].world;
    cur_x_ = kw.m[3][0];
    cur_z_ = kw.m[3][2];
    const float fx = kw.m[2][0];
    const float fz = kw.m[2][2];
    if (std::hypot(fx, fz) > 1e-3f) {
        cur_yaw_ = std::atan2(fx, fz);
    }
}

bool OsakaController::start_routine(std::string_view routine_id,
                                    osaka::audio::SoundManager* audio,
                                    bool immediate,
                                    bool avoid_kotatsu) {
    const RoutineDef* found = nullptr;
    for (const auto& r : kOsakaRoutines) {
        if (r.id == routine_id) {
            found = &r;
            break;
        }
    }
    if (found == nullptr) {
        return false;
    }

    current_routine_ = found;
    remaining_loops_ = std::max(1, found->min_loops);
    use_custom_root_ = false;

    const std::string_view id(found->id);

    // Random floor stroll routine (Osaka_PlanRandomWalk VA 0x0044C8B0).
    if (id == "walk" && walk_anim_ != nullptr && !immediate) {
        // Choose a clear destination point away from Osaka's current spot and away from kotatsu.
        static constexpr Waypoint2D kStrollSpots[] = {
            {-175.0f,  175.0f},
            { 175.0f,  175.0f},
            { 185.0f, -145.0f},
            {-165.0f, -145.0f},
            {   0.0f,  185.0f},
        };
        const Waypoint2D* best = &kStrollSpots[0];
        float best_dist = -1.0f;
        for (const auto& s : kStrollSpots) {
            const float d = std::hypot(s.x - cur_x_, s.z - cur_z_);
            if (d > best_dist) {
                best_dist = d;
                best = &s;
            }
        }
        begin_pose_blend(0.35f);
        plan_walk_waypoints(best->x, best->z, avoid_kotatsu);
        walk_x_ = cur_x_;
        walk_z_ = cur_z_;
        walk_yaw_ = cur_yaw_;
        walk_frame_ = 0.0f;
        phase_ = RoutinePhase::WalkTo;
        current_anim_key_ = "OSAKAWALK04";
        current_anim_ = walk_anim_;
        anim_frame_ = 0.0f;
        current_anim_dur_ = walk_anim_dur_;
        apply_current_pose();
        return true;
    }

    // Determine target routine's world XZ anchor from its first clip's osakaRoot frame 0
    // (Osaka_PlanWalkToAction VA 0x0044C840).
    const char* first_clip = (found->enter_anim != nullptr) ? found->enter_anim : found->loop_anim;
    float target_x = 0.0f;
    float target_z = 0.0f;
    float target_yaw = 0.0f;
    query_anim_root_start(first_clip, target_x, target_z, target_yaw);

    // In-place routines (stand, lightSaber) have raw osakaRoot at (0,0), which overlaps
    // the center kotatsu. Anchor them cleanly at Osaka's current clear floor position instead.
    if (is_in_place_routine(id)) {
        use_custom_root_ = true;
        if (immediate) {
            custom_root_x_ = avoid_kotatsu ? 160.0f : 0.0f;
            custom_root_z_ = avoid_kotatsu ? 140.0f : 0.0f;
            custom_root_yaw_ = 0.0f;
        } else if (avoid_kotatsu && std::hypot(cur_x_, cur_z_) < kKotatsuObstacleRadius + 20.0f) {
            custom_root_x_ = 165.0f;
            custom_root_z_ = 155.0f;
            custom_root_yaw_ = cur_yaw_;
        } else {
            custom_root_x_ = cur_x_;
            custom_root_z_ = cur_z_;
            custom_root_yaw_ = cur_yaw_;
        }
        target_x = custom_root_x_;
        target_z = custom_root_z_;
    }

    const float dist = std::hypot(target_x - cur_x_, target_z - cur_z_);
    if (!immediate && walk_anim_ != nullptr && dist > kWalkMinDistance) {
        // Matches Osaka_QueueWalkToPoint (VA 0x0044C630): 30-frame (~0.35-0.5s) blend into walk.
        begin_pose_blend(0.35f);
        plan_walk_waypoints(target_x, target_z, avoid_kotatsu);
        walk_x_ = cur_x_;
        walk_z_ = cur_z_;
        walk_yaw_ = cur_yaw_;
        walk_frame_ = 0.0f;
        phase_ = RoutinePhase::WalkTo;
        current_anim_key_ = "OSAKAWALK04";
        current_anim_ = walk_anim_;
        anim_frame_ = 0.0f;
        current_anim_dur_ = walk_anim_dur_;
        apply_current_pose();
        return true;
    }

    return enter_target_routine_action(audio, /*snap_pose=*/immediate);
}

bool OsakaController::start_routine_if_unlocked(std::string_view routine_id,
                                                const InventoryState& inventory,
                                                osaka::audio::SoundManager* audio,
                                                bool immediate) {
    for (const auto& r : kOsakaRoutines) {
        if (r.id == routine_id) {
            if (!is_routine_unlocked(r, inventory)) {
                return false;
            }
            return start_routine(routine_id, audio, immediate, inventory.is_owned("kotatsu"));
        }
    }
    return false;
}

void OsakaController::sync_with_inventory(const InventoryState& inventory,
                                          osaka::audio::SoundManager* audio) {
    const bool has_kotatsu = inventory.is_owned("kotatsu");
    if (current_routine_ != nullptr && is_routine_unlocked(*current_routine_, inventory)) {
        return;
    }
    if (inventory.is_owned("chair")) {
        start_routine("chair", audio, /*immediate=*/true, has_kotatsu);
    } else {
        start_routine("stand", audio, /*immediate=*/true, has_kotatsu);
    }
}

const RoutineDef* OsakaController::choose_next_routine(const InventoryState& inventory,
                                                       std::mt19937& rng) const {
    std::vector<const RoutineDef*> candidates;
    candidates.reserve(std::size(kOsakaRoutines));
    for (const auto& r : kOsakaRoutines) {
        if (is_routine_unlocked(r, inventory)) {
            candidates.push_back(&r);
        }
    }
    if (candidates.size() > 1u && current_routine_ != nullptr) {
        candidates.erase(
            std::remove(candidates.begin(), candidates.end(), current_routine_),
            candidates.end());
    }
    if (candidates.empty()) {
        for (const auto& r : kOsakaRoutines) {
            if (std::string_view(r.id) == "stand") {
                return &r;
            }
        }
        return &kOsakaRoutines[std::size(kOsakaRoutines) - 1u];
    }
    std::uniform_int_distribution<size_t> dist(0, candidates.size() - 1u);
    return candidates[dist(rng)];
}

void OsakaController::advance_phase(const InventoryState& inventory,
                                    std::mt19937& rng,
                                    osaka::audio::SoundManager* audio) {
    if (current_routine_ == nullptr) {
        sync_with_inventory(inventory, audio);
        return;
    }

    if (phase_ == RoutinePhase::Enter) {
        if (std::string_view(current_routine_->id) == "door") {
            // Door outing: after OSAKADOOROUT00 finishes, Osaka steps out of the room briefly
            // (roomOut in Osaka_BuildActionQueue VA 0x00445990) before returning via OSAKADOORIN00.
            phase_ = RoutinePhase::Away;
            away_timer_ = 0.0f;
            return;
        }
        phase_ = RoutinePhase::Loop;
        load_phase_anim(current_routine_->loop_anim);
        if (audio != nullptr && current_routine_->sfx_on_loop != nullptr) {
            audio->play(current_routine_->sfx_on_loop);
        }
        return;
    }

    if (phase_ == RoutinePhase::Away) {
        phase_ = RoutinePhase::Loop;
        load_phase_anim(current_routine_->loop_anim);
        if (audio != nullptr && current_routine_->sfx_on_loop != nullptr) {
            audio->play(current_routine_->sfx_on_loop);
        }
        blend_duration_ = 0.0f;
        blend_elapsed_ = 0.0f;
        return;
    }

    if (phase_ == RoutinePhase::Loop) {
        --remaining_loops_;
        if (remaining_loops_ > 0) {
            anim_frame_ = 0.0f;
            return;
        }
        if (current_routine_->exit_anim != nullptr && load_phase_anim(current_routine_->exit_anim)) {
            phase_ = RoutinePhase::Exit;
            return;
        }
    }

    // Authentic daily wakeup allowance (Osaka_OnStateCommit VA 0x0044BF80: "wakeup" -> money += 5000).
    if (std::string_view(current_routine_->id) == "sleep") {
        pending_earned_money_ += kWakeupAllowanceYen;
    }

    // Routine finished -> walk smoothly to the next unlocked autonomous routine!
    ++completed_routines_;
    const RoutineDef* next = choose_next_routine(inventory, rng);
    start_routine(next->id, audio, /*immediate=*/false, inventory.is_owned("kotatsu"));
    if (next->max_loops > next->min_loops) {
        std::uniform_int_distribution<int> ldist(next->min_loops, next->max_loops);
        remaining_loops_ = ldist(rng);
    }
}

void OsakaController::update(float dt_seconds,
                             const InventoryState& inventory,
                             std::mt19937& rng,
                             osaka::audio::SoundManager* audio) {
    const float dt = std::clamp(dt_seconds, 0.0f, 0.1f);
    if (dt <= 0.0f) {
        return;
    }

    if (blend_duration_ > 0.0f && blend_elapsed_ < blend_duration_) {
        blend_elapsed_ = std::min(blend_duration_, blend_elapsed_ + dt);
    }

    if (phase_ == RoutinePhase::Away) {
        away_timer_ += dt;
        if (away_timer_ >= away_duration_) {
            advance_phase(inventory, rng, audio);
            apply_current_pose();
        }
        return;
    }

    if (phase_ == RoutinePhase::WalkTo) {
        if (waypoint_index_ < waypoints_.size()) {
            const Waypoint2D wp = waypoints_[waypoint_index_];
            const float dx = wp.x - walk_x_;
            const float dz = wp.z - walk_z_;
            const float dist = std::hypot(dx, dz);

            if (dist <= kWalkArrivalRadius) {
                walk_x_ = wp.x;
                walk_z_ = wp.z;
                ++waypoint_index_;
            } else {
                const float desired_yaw = std::atan2(dx, dz);
                const float yaw_diff = wrap_pi(desired_yaw - walk_yaw_);
                const float max_turn = kWalkTurnRateRadPerSec * dt;
                walk_yaw_ = wrap_pi(walk_yaw_ + std::clamp(yaw_diff, -max_turn, max_turn));

                // Slow down slightly during sharp turns so Osaka pivots naturally.
                const float align = std::max(0.25f, std::cos(std::min(std::fabs(yaw_diff), kPi * 0.5f)));
                const float step = std::min(dist, kWalkSpeedUnitsPerSec * align * dt);
                walk_x_ += (dx / dist) * step;
                walk_z_ += (dz / dist) * step;

                // Lock walk animation phase directly to stride distance -> zero foot sliding.
                const float frames_per_unit = walk_anim_dur_ / kWalkStrideUnits;
                walk_frame_ = std::fmod(walk_frame_ + step * frames_per_unit, walk_anim_dur_);
                anim_frame_ = walk_frame_;

                if (dist - step <= kWalkArrivalRadius) {
                    walk_x_ = wp.x;
                    walk_z_ = wp.z;
                    ++waypoint_index_;
                }
            }
        }

        if (waypoint_index_ >= waypoints_.size()) {
            cur_x_ = walk_x_;
            cur_z_ = walk_z_;
            cur_yaw_ = walk_yaw_;
            if (current_routine_ != nullptr && std::string_view(current_routine_->id) == "walk") {
                // Stroll routine finished upon reaching floor destination.
                phase_ = RoutinePhase::Exit;
                advance_phase(inventory, rng, audio);
                return;
            }
            enter_target_routine_action(audio, /*snap_pose=*/false);
            return;
        }

        apply_current_pose();
        return;
    }

    if (current_anim_ == nullptr) {
        return;
    }

    anim_frame_ += dt * kAnimFps;
    if (anim_frame_ >= current_anim_dur_) {
        advance_phase(inventory, rng, audio);
        if (phase_ == RoutinePhase::WalkTo || phase_ == RoutinePhase::Away) {
            return;
        }
    }

    apply_current_pose();
}

int32_t OsakaController::consume_earned_money() {
    const int32_t amount = pending_earned_money_;
    pending_earned_money_ = 0;
    return amount;
}

void OsakaController::cycle_face_debug() {
    face_index_ = (face_index_ % 12) + 1;
}

void OsakaController::set_face_index(int face) {
    face_index_ = std::clamp(face, 1, 12);
}

} // namespace osaka::game
