#pragma once

// Autonomous behavioral finite state machine for Osaka with authentic walk-to-target
// locomotion, waypoint avoidance, pose cross-fading, door outings, and wakeup allowance.
// Reversed from Osaka_StateMachine_Tick (VA 0x00411210), Osaka_Update (VA 0x00445630),
// Osaka_BuildActionQueue (VA 0x00445990), Osaka_OnStateCommit (VA 0x0044BF80),
// Osaka_QueueWalkToPoint (VA 0x0044C630), and Osaka_PlanWalkToAction (VA 0x0044C840).

#include "assets/bin_archive.h"
#include "audio/sound_manager.h"
#include "game/item_catalog.h"
#include "hg/hg_types.h"
#include "render/hg_renderer.h"

#include <cstdint>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace osaka::game {

enum class RoutinePhase : uint8_t {
    WalkTo = 0, // Walking smoothly along floor waypoints to next routine's anchor XZ
    Enter  = 1, // Routine enter animation (e.g. OSAKACHAIRDOWN00, OSAKADOOROUT00)
    Away   = 2, // Outside room during "door" outing (roomOut, hidden briefly)
    Loop   = 3, // Main routine loop animation
    Exit   = 4, // Routine exit animation (e.g. OSAKACHAIRUP00, OSAKASLEEPOUT00)
};

struct RoutineDef {
    const char* id;
    const char* required_item; // nullptr if always available
    const char* enter_anim;    // nullptr if no enter transition
    const char* loop_anim;     // required main animation key in animation00.bin
    const char* exit_anim;     // nullptr if no exit transition
    const char* sfx_on_loop;   // optional SFX logical ID played when entering Loop
    int min_loops = 1;
    int max_loops = 2;
};

std::span<const RoutineDef> osaka_routines();

// Returns true iff all required RoomItems for `routine` are owned in `inventory`
// (matches FUN_0044E4B0 gating, e.g. iceCream/milk also require kotatsu + reizouko).
bool is_routine_unlocked(const RoutineDef& routine, const InventoryState& inventory);

class OsakaController {
public:
    // Authentic MotionPlayer rate (VA 0x00402170, _DAT_00505300 = 0.06f frames/ms = 60 fps).
    static constexpr float kAnimFps = 60.0f;
    // Daily wakeup allowance matching Osaka_OnStateCommit (VA 0x0044BF80: money += 5000).
    static constexpr int32_t kWakeupAllowanceYen = 5000;

    bool init(const osaka::assets::BinArchive& model04,
              const osaka::assets::BinArchive& anim00,
              std::string* error_out = nullptr);

    // Starts a specific routine by ID.
    // When `immediate` is true (initial boot / CLI --routine), snaps straight to frame 0.
    // When `immediate` is false (autonomous transition), walks smoothly from Osaka's current
    // XZ position to the target routine's anchor before beginning Enter/Loop.
    bool start_routine(std::string_view routine_id,
                       osaka::audio::SoundManager* audio = nullptr,
                       bool immediate = false,
                       bool avoid_kotatsu = true);

    // Starts a routine only if unlocked in `inventory`; returns false without changing state otherwise.
    bool start_routine_if_unlocked(std::string_view routine_id,
                                   const InventoryState& inventory,
                                   osaka::audio::SoundManager* audio = nullptr,
                                   bool immediate = false);

    // Ensures Osaka's active routine is unlocked in `inventory` (e.g. after load or Reset Save).
    void sync_with_inventory(const InventoryState& inventory,
                             osaka::audio::SoundManager* audio = nullptr);

    // Advances walk locomotion, pose cross-fading, Enter->(Away)->Loop->Exit transitions,
    // updates maruKage shadow, and selects a new autonomous routine when complete.
    void update(float dt_seconds,
                const InventoryState& inventory,
                std::mt19937& rng,
                osaka::audio::SoundManager* audio = nullptr);

    // Debug-only helper to cycle face texture index (1..12).
    void cycle_face_debug();

    int face_index() const { return face_index_; }
    void set_face_index(int face);

    // Consumes authentic earnings accrued by Osaka's routines (e.g. +5000 YEN on wakeup).
    int32_t consume_earned_money();

    bool is_visible() const { return phase_ != RoutinePhase::Away; }
    const RoutineDef* current_routine() const { return current_routine_; }
    RoutinePhase current_phase() const { return phase_; }
    const std::string& current_anim_key() const { return current_anim_key_; }
    const osaka::hg::HgFile* current_anim() const { return current_anim_; }
    float current_anim_frame() const { return anim_frame_; }
    float current_anim_duration() const { return current_anim_dur_; }
    uint32_t completed_routines() const { return completed_routines_; }

    osaka::render::Vec3 koshi_world_position() const {
        return scene_.node_world_position("koshi");
    }

    const osaka::render::HgSceneState& scene_state() const { return scene_; }
    osaka::render::HgSceneState& scene_state() { return scene_; }

private:
    struct Waypoint2D {
        float x = 0.0f;
        float z = 0.0f;
    };

    const osaka::hg::HgFile* get_or_load_anim(const char* anim_key, float* out_duration = nullptr);
    bool load_phase_anim(const char* anim_key);
    bool query_anim_root_start(const char* anim_key,
                               float& out_x,
                               float& out_z,
                               float& out_yaw);
    void plan_walk_waypoints(float target_x, float target_z, bool avoid_kotatsu);
    void begin_pose_blend(float duration_sec);
    bool enter_target_routine_action(osaka::audio::SoundManager* audio, bool snap_pose);
    void apply_current_pose();
    void update_tracked_ground_pose();
    void advance_phase(const InventoryState& inventory,
                       std::mt19937& rng,
                       osaka::audio::SoundManager* audio);
    const RoutineDef* choose_next_routine(const InventoryState& inventory, std::mt19937& rng) const;

    const osaka::assets::BinArchive* anim00_ = nullptr;
    osaka::render::HgSceneState scene_;
    std::unordered_map<std::string, osaka::hg::HgFile> anim_cache_;

    const RoutineDef* current_routine_ = nullptr;
    RoutinePhase phase_ = RoutinePhase::Loop;
    int remaining_loops_ = 1;
    std::string current_anim_key_;
    const osaka::hg::HgFile* current_anim_ = nullptr;
    float anim_frame_ = 0.0f;
    float current_anim_dur_ = 0.0f;
    int face_index_ = 1;
    uint32_t completed_routines_ = 0;

    // Ground locomotion state (Osaka_PlanWalkToAction VA 0x0044C840 / OSAKAWALK04).
    const osaka::hg::HgFile* walk_anim_ = nullptr;
    float walk_anim_dur_ = 60.0f;
    float cur_x_ = 0.0f;
    float cur_z_ = 0.0f;
    float cur_yaw_ = 0.0f;
    float walk_x_ = 0.0f;
    float walk_z_ = 0.0f;
    float walk_yaw_ = 0.0f;
    float walk_frame_ = 0.0f;
    std::vector<Waypoint2D> waypoints_;
    size_t waypoint_index_ = 0;

    // Optional world placement override for in-place routines (stand, lightSaber).
    bool use_custom_root_ = false;
    float custom_root_x_ = 0.0f;
    float custom_root_z_ = 0.0f;
    float custom_root_yaw_ = 0.0f;

    // Door outing (roomOut) timer.
    float away_timer_ = 0.0f;
    float away_duration_ = 3.5f;

    // Smooth skeleton cross-fade state (MotionPlayer_QueueTick VA 0x00402170 blend).
    osaka::render::HgSceneState::PoseSnapshot blend_from_pose_;
    float blend_elapsed_ = 0.0f;
    float blend_duration_ = 0.0f;

    // Authentic yen earned by routines (consumed by GameSession::update).
    int32_t pending_earned_money_ = 0;
};

} // namespace osaka::game
