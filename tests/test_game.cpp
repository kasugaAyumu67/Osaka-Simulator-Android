#include "assets/bin_archive.h"
#include "assets/bin_manifest.h"
#include "audio/sound_manager.h"
#include "engine/camera.h"
#include "game/ending_sequence.h"
#include "game/item_catalog.h"
#include "game/osaka_fsm.h"
#include "game/room_props.h"
#include "game/tsuhan_tv.h"
#include "hg/hg_loader.h"
#include "platform/config.h"
#include "platform/save_data.h"
#include "render/hg_renderer.h"
#include "ui/config_menu.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s\n", msg);
        ++g_failures;
    }
}

bool vec3_finite(const osaka::render::Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

struct NdcBounds {
    float min_x = 1e9f, max_x = -1e9f;
    float min_y = 1e9f, max_y = -1e9f;
    float min_z = 1e9f, max_z = -1e9f;
    size_t vertex_count = 0;

    bool inside_frustum() const {
        return vertex_count > 0 &&
               min_x >= -1.0f && max_x <= 1.0f &&
               min_y >= -1.0f && max_y <= 1.0f &&
               min_z >= -1.0f && max_z <= 1.0f;
    }
};

NdcBounds project_scene_ndc(const osaka::render::HgSceneState& scene,
                            const osaka::render::Mat4& view_proj,
                            std::string_view only_node = {}) {
    NdcBounds b{};
    for (const auto& node : scene.nodes()) {
        if (!node.effective_visible || node.mesh_index < 0) {
            continue;
        }
        if (!only_node.empty() && node.name != only_node) {
            continue;
        }
        const auto& mesh = scene.file().meshes[static_cast<size_t>(node.mesh_index)];
        const auto& w = node.world;
        for (const auto& sub : mesh.submeshes) {
            const int gi = scene.find_geometry(sub.geometry_name);
            if (gi < 0) {
                continue;
            }
            for (const auto& v : scene.file().geometries[static_cast<size_t>(gi)].vertices) {
                const float wx = v.pos[0] * w.m[0][0] + v.pos[1] * w.m[1][0] +
                                 v.pos[2] * w.m[2][0] + w.m[3][0];
                const float wy = v.pos[0] * w.m[0][1] + v.pos[1] * w.m[1][1] +
                                 v.pos[2] * w.m[2][1] + w.m[3][1];
                const float wz = v.pos[0] * w.m[0][2] + v.pos[1] * w.m[1][2] +
                                 v.pos[2] * w.m[2][2] + w.m[3][2];
                const float cx = wx * view_proj.m[0][0] + wy * view_proj.m[1][0] +
                                 wz * view_proj.m[2][0] + view_proj.m[3][0];
                const float cy = wx * view_proj.m[0][1] + wy * view_proj.m[1][1] +
                                 wz * view_proj.m[2][1] + view_proj.m[3][1];
                const float cz = wx * view_proj.m[0][2] + wy * view_proj.m[1][2] +
                                 wz * view_proj.m[2][2] + view_proj.m[3][2];
                const float cw = wx * view_proj.m[0][3] + wy * view_proj.m[1][3] +
                                 wz * view_proj.m[2][3] + view_proj.m[3][3];
                if (std::fabs(cw) < 1e-6f) {
                    continue;
                }
                const float nx = cx / cw;
                const float ny = cy / cw;
                const float nz = cz / cw;
                b.min_x = std::min(b.min_x, nx);
                b.max_x = std::max(b.max_x, nx);
                b.min_y = std::min(b.min_y, ny);
                b.max_y = std::max(b.max_y, ny);
                b.min_z = std::min(b.min_z, nz);
                b.max_z = std::max(b.max_z, nz);
                ++b.vertex_count;
            }
        }
    }
    return b;
}

void test_catalog_and_inventory_unit() {
    const auto cat = osaka::game::item_catalog();
    check(cat.size() == 85u, "item_catalog has exactly 85 items");

    // Verify strictly ascending alphabetical order matching tsu_han.dat.
    bool sorted = true;
    for (size_t i = 1; i < cat.size(); ++i) {
        if (std::string_view(cat[i - 1].id) >= std::string_view(cat[i].id)) {
            sorted = false;
            break;
        }
    }
    check(sorted, "item_catalog is strictly alphabetically sorted");

    const auto* ending = osaka::game::find_item_def("ending");
    check(ending != nullptr && ending->category == osaka::game::ItemCategory::Ending,
          "ending item exists with ItemCategory::Ending");

    // New Game & SaveData round-trip.
    osaka::game::InventoryState inv;
    inv.reset_new_game();
    check(inv.total_items() == 85u, "InventoryState has 85 slots");
    check(inv.is_owned("clothDefault"), "clothDefault owned on New Game");
    check(!inv.is_owned("ending"), "ending not owned on New Game");

    inv.set_money(12345);
    inv.unlock("nekoMimi");
    osaka::platform::SaveData save{};
    inv.store_to_save(save);
    check(save.items.size() == 85u, "SaveData serialized 85 items");
    check(save.money == 12345, "SaveData serialized money");

    osaka::game::InventoryState reloaded;
    reloaded.load_from_save(save);
    check(reloaded.money() == 12345, "reloaded money matches");
    check(reloaded.is_owned("nekoMimi"), "reloaded nekoMimi owned");
    check(reloaded.unlocked_count() == inv.unlocked_count(), "reloaded unlock count matches");

    // 4x RoomItem weighting (VA 0x004452F0):
    // Leave only 1 RoomItem ("bodyBlade") and 1 Outfit ("clothAzmanga") + "ending" unowned.
    osaka::game::InventoryState weighted;
    for (const auto& def : cat) {
        weighted.set_owned(def.id, true);
    }
    weighted.set_owned("bodyBlade", false);
    weighted.set_owned("clothAzmanga", false);
    weighted.set_owned("ending", false);
    weighted.set_money(50000);

    std::mt19937 rng(42u);
    int room_picks = 0;
    int outfit_picks = 0;
    constexpr int kTrials = 4000;
    for (int i = 0; i < kTrials; ++i) {
        const auto* offer = weighted.pick_next_shop_offer(rng);
        check(offer != nullptr, "weighted offer non-null");
        if (offer && std::string_view(offer->id) == "bodyBlade") {
            ++room_picks;
        } else if (offer && std::string_view(offer->id) == "clothAzmanga") {
            ++outfit_picks;
        }
    }
    const double room_ratio = static_cast<double>(room_picks) / static_cast<double>(kTrials);
    check(room_picks + outfit_picks == kTrials, "only the 2 non-ending unowned items were picked");
    check(room_ratio > 0.72 && room_ratio < 0.88,
          "RoomItem receives ~4x weight (80% vs 20%) in pick_next_shop_offer");

    // Ending trigger: when all 84 other items are owned, pick_next_shop_offer MUST return "ending".
    weighted.set_owned("bodyBlade", true);
    weighted.set_owned("clothAzmanga", true);
    weighted.set_money(0);
    const auto* end_offer = weighted.pick_next_shop_offer(rng);
    check(end_offer != nullptr && std::string_view(end_offer->id) == "ending",
          "pick_next_shop_offer returns ending when 84/84 other items are owned");

    weighted.set_owned("ending", true);
    check(weighted.pick_next_shop_offer(rng) == nullptr,
          "pick_next_shop_offer returns nullptr when 85/85 items are owned");

    // Outfit & accessory cycling.
    inv.unlock("clothAzmanga");
    const auto* o1 = inv.cycle_owned_outfit();
    check(o1 != nullptr && inv.is_owned(o1->id), "cycle_owned_outfit selects owned outfit");
    const auto* a1 = inv.cycle_owned_accessory();
    check(a1 == nullptr || inv.is_owned(a1->id), "cycle_owned_accessory selects owned or none");
}

void test_shop_and_time_unit() {
    osaka::game::InventoryState inv;
    inv.reset_new_game();
    inv.set_money(500);

    osaka::game::TsuHanTVController shop;
    shop.init_headless();
    shop.set_auto_broadcast(false);
    shop.set_yen_per_second(100.0f);

    std::mt19937 rng(7u);
    // Passive yen accrual while inactive.
    shop.update(2.0f, inv, rng, nullptr);
    check(inv.money() == 700, "passive yen accrual adds 200 yen over 2s");

    // Broadcast + insufficient funds check + TsuHanTV_HitTestBuyButton (VA 0x00426860).
    const auto* chair = osaka::game::find_item_def("chair");
    check(chair != nullptr, "chair item exists");
    inv.set_owned("chair", false);
    check(shop.start_broadcast(chair, inv.money(), nullptr), "start_broadcast succeeds");
    check(shop.state() == osaka::game::ShopState::Broadcasting, "shop state is Broadcasting");
    // At 640x640, tv_x=+15000, tv_y=-4000, tv_scale=1.0:
    // Screen center (320, 320) -> local_x = -15000 (in [-32000,0)), local_y = +4000 (in [0,24000)) -> HIT!
    check(shop.hit_test_buy_button(320.0f, 320.0f, 640, 640),
          "TsuHanTV_HitTestBuyButton hits center of TV screen at 640x640");
    check(!shop.hit_test_buy_button(620.0f, 620.0f, 640, 640),
          "TsuHanTV_HitTestBuyButton misses outside bottom-right corner at 640x640");
    check(shop.hit_test_buy_button(600.0f, 600.0f, 1200, 1200),
          "TsuHanTV_HitTestBuyButton scales cleanly to 1200x1200");
    check(shop.purchase_current_offer(inv, nullptr) == osaka::game::PurchaseResult::InsufficientFunds,
          "purchase fails with InsufficientFunds when money < price");
    check(!inv.is_owned("chair"), "chair remains unowned after failed purchase");

    // Sufficient funds purchase + money dial roll + closing transition.
    inv.set_money(chair->price + 1000);
    const auto res = shop.purchase_current_offer(inv, nullptr);
    check(res == osaka::game::PurchaseResult::Ok, "purchase succeeds with sufficient yen");
    check(inv.is_owned("chair"), "chair unlocked after purchase");
    check(inv.money() == 1000, "exact price deducted from inventory");
    check(shop.state() == osaka::game::ShopState::RollingMoney,
          "shop transitions to RollingMoney after purchase");

    for (int i = 0; i < 120 && shop.state() != osaka::game::ShopState::Inactive; ++i) {
        shop.update(0.05f, inv, rng, nullptr);
    }
    check(shop.state() == osaka::game::ShopState::Inactive,
          "shop completes RollingMoney -> Closing -> Inactive");
    check(shop.displayed_money() == 1000, "displayed_money settles at 1000");

    // Purchasing "ending" sets ending_requested flag once.
    const auto* ending = osaka::game::find_item_def("ending");
    inv.set_money(ending->price + 500);
    check(shop.start_broadcast(ending, inv.money(), nullptr), "start ending broadcast");
    check(shop.is_ending_offer(), "shop recognizes ending offer");
    check(shop.purchase_current_offer(inv, nullptr) == osaka::game::PurchaseResult::TriggeredEnding,
          "purchasing ending returns TriggeredEnding");
    check(shop.consume_ending_requested(), "consume_ending_requested returns true once");
    check(!shop.consume_ending_requested(), "consume_ending_requested resets after consumption");

    // Dismiss broadcast.
    shop.dismiss_broadcast(nullptr);
    check(!shop.is_active(), "dismiss_broadcast returns shop to Inactive");

    // RoomTimeController classification (VA 0x0045B5F0).
    for (int h = 0; h < 24; ++h) {
        const auto tod = osaka::game::RoomTimeController::classify_hour(h);
        if (h >= 7 && h < 16) {
            check(tod == osaka::game::TimeOfDay::Day, "07..15 classified as Day");
        } else if (h >= 16 && h < 18) {
            check(tod == osaka::game::TimeOfDay::Evening, "16..17 classified as Evening");
        } else {
            check(tod == osaka::game::TimeOfDay::Night, "18..06 classified as Night");
        }
    }

    // Path guard check.
    check(osaka::game::is_path_inside_dir("/tmp/orig/sub", "/tmp/orig"),
          "subdirectory detected inside forbidden data_dir");
    check(osaka::game::is_path_inside_dir("/tmp/orig", "/tmp/orig"),
          "exact forbidden data_dir detected");
    check(!osaka::game::is_path_inside_dir("/tmp/orig_save", "/tmp/orig"),
          "sibling directory allowed outside forbidden data_dir");
}

void test_full_loop_with_assets(const fs::path& data_dir, const fs::path& tmp_dir) {
    osaka::assets::BinArchive model00, model01, model02, model03, model04;
    osaka::assets::BinArchive anim00, anim01, anim03;
    std::string err;

    check(model00.load(data_dir, *osaka::assets::find_archive("model00"), &err), "load model00");
    check(model01.load(data_dir, *osaka::assets::find_archive("model01"), &err), "load model01");
    check(model02.load(data_dir, *osaka::assets::find_archive("model02"), &err), "load model02");
    check(model03.load(data_dir, *osaka::assets::find_archive("model03"), &err), "load model03");
    check(model04.load(data_dir, *osaka::assets::find_archive("model04"), &err), "load model04");
    check(anim00.load(data_dir, *osaka::assets::find_archive("animation00"), &err), "load anim00");
    check(anim01.load(data_dir, *osaka::assets::find_archive("animation01"), &err), "load anim01");
    check(anim03.load(data_dir, *osaka::assets::find_archive("animation03"), &err), "load anim03");

    osaka::hg::HgFile room_file;
    check(osaka::hg::parse_hg_stream(model00.find("ROOM"), room_file, 0xFFFFFFFFu, &err),
          "parse ROOM.hgm");
    osaka::render::HgSceneState room_scene;
    room_scene.init_from_file(std::move(room_file));

    // Clean temporary save dir.
    std::error_code ec;
    fs::remove_all(tmp_dir, ec);
    fs::create_directories(tmp_dir, ec);

    osaka::platform::AppConfig cfg = osaka::platform::AppConfig::defaults();
    osaka::audio::SoundManager audio;
    check(audio.init(data_dir, cfg, osaka::audio::AudioBackend::Null, &err),
          "init SoundManager (Null)");

    osaka::game::GameSession session;
    session.seed_rng(1337u);
    check(session.init(model01, model03, model04, anim00, anim01, anim03, &err),
          "GameSession::init succeeds with original archives");

    // Load original tsu_han.dat read-only and verify 1-to-1 parity with 85-item catalog.
    osaka::platform::SaveData orig_dat{};
    check(osaka::platform::load_dat_file(data_dir / "tsu_han.dat", orig_dat, &err),
          "load original tsu_han.dat");
    check(orig_dat.items.size() == 85u, "original tsu_han.dat has 85 items");
    const auto cat = osaka::game::item_catalog();
    bool ids_match = (orig_dat.items.size() == cat.size());
    for (size_t i = 0; i < cat.size() && ids_match; ++i) {
        if (orig_dat.items[i].name != cat[i].id) {
            ids_match = false;
        }
    }
    check(ids_match, "all 85 item_catalog IDs match original tsu_han.dat 1-to-1 in exact order");

    osaka::engine::RoomCamera camera;
    check(session.load_progress(data_dir, tmp_dir, cfg, &camera, &err),
          "load_progress reads original tsu_han.dat when save_dir has no save yet");
    check(session.inventory().money() == 7940, "loaded original money == 7940");
    check(session.inventory().unlocked_count() == 19u, "loaded original unlocked_count == 19");

    // Verify all 39 cataloged accessory nodes exist verbatim inside OSAKA.hgm and start HIDDEN.
    size_t acce_checked = 0;
    bool all_acce_nodes_exist = true;
    bool all_acce_start_hidden = true;
    for (const auto& def : cat) {
        if (def.accessory_node != nullptr) {
            ++acce_checked;
            const int nidx = session.osaka().scene_state().find_node(def.accessory_node);
            if (nidx < 0) {
                std::fprintf(stderr, "Missing OSAKA.hgm node for %s: %s\n", def.id, def.accessory_node);
                all_acce_nodes_exist = false;
            } else if (session.osaka().scene_state().nodes()[static_cast<size_t>(nidx)].effective_visible) {
                std::fprintf(stderr, "Accessory node visible on init: %s (%s)\n", def.id, def.accessory_node);
                all_acce_start_hidden = false;
            }
        }
    }
    check(acce_checked == 39u && all_acce_nodes_exist,
          "all 39 cataloged accessory nodes exist verbatim in OSAKA.hgm");
    check(all_acce_start_hidden,
          "all 39 accessory nodes (incl. muneAcce, koshiAcce, capNeneko, bracelets) start hidden");
    {
        const auto* haibane = osaka::game::find_item_def("haibane");
        const auto* cloth_def = osaka::game::find_item_def("clothDefault");
        check(haibane != nullptr && haibane->category == osaka::game::ItemCategory::Accessory &&
                  std::string_view(haibane->accessory_node) == "angelWing",
              "haibane is classified as Accessory (angelWing) matching FUN_0044CB50");
        check(cloth_def != nullptr && cloth_def->outfit_model != nullptr &&
                  std::string_view(cloth_def->outfit_model) == "CLOTH",
              "clothDefault maps to static non-dynamic CLOTH.hgm matching FUN_0044D510");

        // Exclusivity test: equip owned accessories one by one and confirm zero stacking.
        auto& inv = session.inventory();
        inv.set_owned("chiyoMimi", true);
        inv.set_owned("haibane", true);
        inv.set_owned("nekoMimi", true);
        inv.set_owned("witchCap", false);
        check(!inv.equip_accessory("witchCap"), "unowned accessory cannot be equipped");

        for (const char* acc_id : {"chiyoMimi", "haibane", "nekoMimi"}) {
            check(inv.equip_accessory(acc_id), "equip owned accessory succeeds");
            inv.apply_equipment_visuals(session.osaka().scene_state(), nullptr, 1);
            session.osaka().scene_state().update_world_matrices();
            const auto* equipped = inv.equipped_accessory();
            size_t visible_acce = 0;
            for (const auto& def : cat) {
                if (def.accessory_node != nullptr) {
                    const int idx = session.osaka().scene_state().find_node(def.accessory_node);
                    if (idx >= 0 &&
                        session.osaka().scene_state().nodes()[static_cast<size_t>(idx)].effective_visible) {
                        ++visible_acce;
                        check(equipped != nullptr &&
                                  std::string_view(def.accessory_node) == equipped->accessory_node,
                              "only the single equipped accessory is visible");
                    }
                }
            }
            check(visible_acce == 1u, "exactly 1 accessory visible at a time (no stacking)");
            if (std::string_view(acc_id) == "chiyoMimi") {
                const int ridx = session.osaka().scene_state().find_node("osageChiyoR");
                const int lidx = session.osaka().scene_state().find_node("osageChiyoL");
                check(ridx >= 0 && lidx >= 0 &&
                          session.osaka().scene_state().nodes()[static_cast<size_t>(ridx)].effective_visible &&
                          session.osaka().scene_state().nodes()[static_cast<size_t>(lidx)].effective_visible,
                      "chiyoMimi enables osageChiyoR and osageChiyoL children");
            }
        }
        inv.equip_accessory("");
        inv.apply_equipment_visuals(session.osaka().scene_state(), nullptr, 1);
        session.osaka().scene_state().update_world_matrices();
        // Restore original save inventory state before subsequent tests.
        check(session.load_progress(data_dir, tmp_dir, cfg, &camera, &err),
              "restore original save state after accessory exclusivity test");
    }

    // Verify RoomPropsManager loads all 23 room props (18 permanent + 5 handheld) + 10 outfit meshes,
    // and enforces strict RoomItem persistence (Kotatsu regression).
    osaka::game::RoomPropsManager props;
    check(props.init(model00, model04, &err), "RoomPropsManager::init loads all props & outfits");
    check(props.loaded_prop_count() == 23u, "RoomPropsManager loaded all 23 room props");
    check(props.loaded_outfit_mesh_count() == 10u, "RoomPropsManager loaded all 10 model04 outfits");
    {
        size_t perm_count = 0;
        size_t hand_count = 0;
        for (const auto& def : cat) {
            if (def.category != osaka::game::ItemCategory::RoomItem) continue;
            const auto* p = props.find_prop(def.id);
            if (p != nullptr) {
                if (p->permanent_in_room) ++perm_count;
                else ++hand_count;
            }
        }
        check(perm_count == 18u && hand_count == 5u,
              "exact model00.bin split: 18 permanent placed room props and 5 hidden-at-rest hand props");

        // Kotatsu regression #1: when unowned, kotatsu MUST NEVER spawn even if routine is forced.
        session.inventory().set_owned("kotatsu", false);
        check(!session.osaka().start_routine_if_unlocked("kotatsu", session.inventory(), nullptr, true),
              "start_routine_if_unlocked rejects unowned kotatsu");
        session.osaka().start_routine("kotatsu", nullptr, /*immediate=*/true, false);
        props.update(session.inventory(), session.osaka());
        check(props.find_prop("kotatsu") != nullptr && !props.find_prop("kotatsu")->visible_now,
              "unowned kotatsu NEVER spawns even when forced into kotatsu routine");

        // Kotatsu regression #2: when owned, kotatsu stays continuously visible across chair/walk/stand.
        session.inventory().set_owned("kotatsu", true);
        session.osaka().start_routine("chair", nullptr, /*immediate=*/true, true);
        props.update(session.inventory(), session.osaka());
        check(props.find_prop("kotatsu")->visible_now,
              "owned kotatsu stays continuously visible while Osaka sits on chair");
        session.osaka().start_routine("watchTV", nullptr, /*immediate=*/false, true);
        props.update(session.inventory(), session.osaka());
        check(props.find_prop("kotatsu")->visible_now,
              "owned kotatsu stays continuously visible while Osaka walks across the room");

        // Hand prop invariant: milk stays hidden during idle/Enter, appears only during Loop in Osaka's hand.
        session.inventory().set_owned("milk", true);
        session.inventory().set_owned("reizouko", true);
        session.osaka().start_routine("chair", nullptr, /*immediate=*/true, true);
        props.update(session.inventory(), session.osaka());
        check(!props.find_prop("milk")->visible_now,
              "owned hand prop milk stays hidden when Osaka is doing another routine");

        session.osaka().start_routine("milk", nullptr, /*immediate=*/true, true);
        props.update(session.inventory(), session.osaka());
        check(session.osaka().current_phase() == osaka::game::RoutinePhase::Enter &&
                  !props.find_prop("milk")->visible_now,
              "hand prop milk stays hidden during OSAKAEATDOWN00 Enter phase");
        // Advance through Enter into Loop and verify milk appears in Osaka's hand (not behind wall z=-382).
        for (int i = 0; i < 600 && session.osaka().current_phase() != osaka::game::RoutinePhase::Loop; ++i) {
            session.update(0.05f, room_scene, &audio);
        }
        props.update(session.inventory(), session.osaka());
        const auto* milkp = props.find_prop("milk");
        const auto milk_pos = milkp->scene.node_world_position("milk");
        const auto hand_pos = session.osaka().scene_state().node_world_position("osakaHandlingR");
        const float hand_dist = std::hypot(milk_pos.x - hand_pos.x, milk_pos.z - hand_pos.z);
        check(milkp->visible_now && hand_dist < 40.0f && milk_pos.z > -200.0f,
              "owned hand prop milk appears during Loop attached to Osaka's hand");

        // TV pre-ending vs post-ending CRT/LCD swap (FUN_004452A0).
        session.inventory().set_owned("ending", false);
        props.update(session.inventory(), session.osaka());
        const auto* tvp = props.find_prop("tv");
        const int crt_idx = tvp->scene.find_node("Tv");
        const int lcd_idx = tvp->scene.find_node("tv2003lcdvc");
        check(crt_idx >= 0 && lcd_idx >= 0 &&
                  tvp->scene.nodes()[static_cast<size_t>(crt_idx)].effective_visible &&
                  !tvp->scene.nodes()[static_cast<size_t>(lcd_idx)].effective_visible,
              "TV shows CRT (Tv) and hides LCD (tv2003lcdvc) before ending is owned");

        session.inventory().set_owned("ending", true);
        props.update(session.inventory(), session.osaka());
        check(!tvp->scene.nodes()[static_cast<size_t>(crt_idx)].effective_visible &&
                  tvp->scene.nodes()[static_cast<size_t>(lcd_idx)].effective_visible,
              "TV hides CRT and shows post-ending LCD (tv2003lcdvc) once ending is owned");

        // Restore original save inventory state.
        check(session.load_progress(data_dir, tmp_dir, cfg, &camera, &err),
              "restore save state after RoomItem persistence tests");
    }
    props.update(session.inventory(), session.osaka());
    check(props.visible_prop_count() >= 4u, "owned furniture props are visible in room");
    check(props.find_prop("chair") != nullptr && props.find_prop("chair")->visible_now,
          "owned chair prop is visible");

    // Verify FSM gating: with only starter items (no kotatsu/reizouko/senpuki/segway),
    // autonomous selection NEVER picks an unowned routine, and milk/iceCream require kotatsu+reizouko.
    {
        osaka::game::InventoryState starter_inv;
        starter_inv.reset_new_game();
        starter_inv.set_owned("milk", true);
        starter_inv.set_owned("iceCream", true);
        for (const auto& r : osaka::game::osaka_routines()) {
            const std::string_view rid(r.id);
            if (rid == "kotatsu" || rid == "senpuki" || rid == "segway" ||
                rid == "reizouko" || rid == "conga" || rid == "lightSaber" ||
                rid == "teleporter" || rid == "milk" || rid == "iceCream") {
                check(!osaka::game::is_routine_unlocked(r, starter_inv),
                      "unowned RoomItem (and milk/iceCream without kotatsu+reizouko) gated off in FSM");
            }
        }
        // Unlock kotatsu + reizouko -> milk & iceCream now unlocked!
        starter_inv.set_owned("kotatsu", true);
        starter_inv.set_owned("reizouko", true);
        for (const auto& r : osaka::game::osaka_routines()) {
            if (std::string_view(r.id) == "milk" || std::string_view(r.id) == "iceCream") {
                check(osaka::game::is_routine_unlocked(r, starter_inv),
                      "milk/iceCream unlock once kotatsu + reizouko + item are owned");
            }
        }
    }

    // Verify ConfigMenu extracts exact hitboxes from CONFIGMENU.hgm nodes (e.g. ok0 at x=+124, z=+136).
    osaka::ui::ConfigMenuController cfg_menu;
    check(cfg_menu.init(model02, &err), "ConfigMenuController::init loads CONFIGMENU.hgm");
    const auto& ok_r = cfg_menu.close_button_rect();
    check(ok_r.contains(124.0f, 136.0f), "ConfigMenu ok0 hitbox matches CONFIGMENU.hgm node (124,136)");
    const auto& quit_r = cfg_menu.exit_button_rect();
    check(quit_r.contains(8.0f, 136.0f), "ConfigMenu quit0 hitbox matches CONFIGMENU.hgm node (8,136)");
    const auto& init_r = cfg_menu.clear_button_rect();
    check(init_r.contains(-108.0f, 136.0f),
          "ConfigMenu initialize0 hitbox matches CONFIGMENU.hgm node (-108,136)");

    // Verify CONFIGMENU.hgm projected vertices lie strictly inside visible NDC [-1, 1] across resolutions.
    const int test_res[][2] = {{640, 640}, {800, 800}, {1200, 1200}, {800, 600}, {1920, 1080}};
    bool all_cfg_ndc_ok = true;
    for (const auto& res : test_res) {
        auto& cfg_scene = cfg_menu.scene_state();
        cfg_scene.reset_to_rest_pose();
        cfg_scene.update_world_matrices(
            osaka::ui::ConfigMenuController::compute_root_matrix(res[0], res[1]));
        const auto cfg_vp = osaka::ui::ConfigMenuController::compute_ui_view_proj(res[0], res[1]);
        const auto bg_b = project_scene_ndc(cfg_scene, cfg_vp, "backgroundShape");
        const auto ok_b = project_scene_ndc(cfg_scene, cfg_vp, "ok0Shape");
        const auto star_b = project_scene_ndc(cfg_scene, cfg_vp, "starShape");
        const auto dlg_b = project_scene_ndc(cfg_scene, cfg_vp, "dialogQuitShape");
        if (!bg_b.inside_frustum() || !ok_b.inside_frustum() || !star_b.inside_frustum() ||
            !dlg_b.inside_frustum() || !(dlg_b.max_z < ok_b.min_z && ok_b.max_z < bg_b.min_z)) {
            all_cfg_ndc_ok = false;
        }
    }
    check(all_cfg_ndc_ok,
          "CONFIGMENU.hgm projects strictly inside NDC [-1,1] with valid front-to-back depth");

    // Verify TSU_HANTV itemNamePlate, clothSpriteImage, and ALL 23 3D RoomItem previews
    // project strictly inside visible NDC [-1, 1] at 640x640 and 1200x1200.
    {
        const auto tv_vp_640 = osaka::game::TsuHanTVController::compute_ui_view_proj(640, 640);
        const auto tv_root_640 = osaka::game::TsuHanTVController::compute_tv_root_matrix(640, 640);
        osaka::render::HgSceneState tv_copy = session.shop().scene_state();
        tv_copy.clear_visible_overrides();
        tv_copy.reset_to_rest_pose();
        tv_copy.update_world_matrices(tv_root_640);
        const auto plate_b = project_scene_ndc(tv_copy, tv_vp_640, "itemNamePlateShape");
        const auto sprite_b = project_scene_ndc(tv_copy, tv_vp_640, "clothSpriteImageShape");
        check(plate_b.inside_frustum(),
              "TSU_HANTV itemNamePlateShape projects strictly inside NDC [-1,1]");
        check(sprite_b.inside_frustum(),
              "TSU_HANTV clothSpriteImageShape projects strictly inside NDC [-1,1]");

        size_t props_checked = 0;
        bool all_props_ndc_ok = true;
        for (const auto& def : cat) {
            if (def.category != osaka::game::ItemCategory::RoomItem || def.room_model == nullptr) {
                continue;
            }
            const auto* p = props.find_prop(def.id);
            if (!p) {
                all_props_ndc_ok = false;
                continue;
            }
            ++props_checked;
            for (const int sz : {640, 1200}) {
                const auto vp = osaka::game::TsuHanTVController::compute_ui_view_proj(sz, sz);
                const auto pm = osaka::game::TsuHanTVController::compute_item_preview_matrix(
                    p->bound_center, p->bound_radius, 0.7f, sz, sz);
                osaka::render::HgSceneState ps;
                p->build_preview_scene(ps, pm);
                const auto b = project_scene_ndc(ps, vp);
                const float cx = 0.5f * (b.min_x + b.max_x);
                const float cy = 0.5f * (b.min_y + b.max_y);
                if (!b.inside_frustum() || cx < -0.25f || cx > 0.55f || cy < 0.0f || cy > 0.65f) {
                    std::fprintf(stderr,
                                 "[NDC FAIL] prop %s @%d: x=[%.3f,%.3f] y=[%.3f,%.3f] z=[%.3f,%.3f]\n",
                                 def.id, sz, b.min_x, b.max_x, b.min_y, b.max_y, b.min_z, b.max_z);
                    all_props_ndc_ok = false;
                }
            }
        }
        check(props_checked == 23u && all_props_ndc_ok,
              "all 23 TSU_HANTV 3D RoomItem previews project inside NDC [-1,1] in TV window");
    }

    // Verify strict write guard against data_dir for both tsu_han.dat and tsu_han.cfg.
    check(!session.save_progress(data_dir, data_dir, &camera, &err),
          "save_progress refuses writing directly into data_dir");
    check(!session.save_progress(data_dir, data_dir / "subdir", &camera, &err),
          "save_progress refuses writing into subdirectory of data_dir");
    check(!osaka::game::GameSession::save_config(data_dir, data_dir, cfg, &err),
          "save_config refuses writing directly into data_dir");
    {
        osaka::platform::AppConfig custom_cfg = osaka::platform::AppConfig::defaults();
        custom_cfg.window_config = 1;
        custom_cfg.window_mode = 1;
        custom_cfg.topmost_mode = 1;
        custom_cfg.fix_mode = 1;
        custom_cfg.sound_mode = 0;
        custom_cfg.camera_mode = 0;
        custom_cfg.hirahira_mode = 0;
        custom_cfg.clear_mode = 0;
        check(osaka::game::GameSession::save_config(data_dir, tmp_dir, custom_cfg, &err),
              "save_config writes tsu_han.cfg into tmp_dir");
        osaka::platform::AppConfig loaded_cfg{};
        check(osaka::game::GameSession::load_config(data_dir, tmp_dir, loaded_cfg, &err),
              "load_config reloads tsu_han.cfg from tmp_dir");
        check(loaded_cfg.window_config == 1 && loaded_cfg.window_mode == 1 &&
                  loaded_cfg.topmost_mode == 1 && loaded_cfg.fix_mode == 1 &&
                  loaded_cfg.sound_mode == 0 && loaded_cfg.camera_mode == 0 &&
                  loaded_cfg.hirahira_mode == 0 && loaded_cfg.clear_mode == 0,
              "save_config/load_config round-trip preserves 100% of tsu_han.cfg fields");
        fs::remove(tmp_dir / "tsu_han.cfg", ec);
    }

    // Step Osaka FSM through full Enter -> Loop -> Exit cycles.
    session.shop().set_auto_broadcast(false);
    check(session.osaka().start_routine("chair", &audio, /*immediate=*/true), "start chair routine");
    bool saw_enter = (session.osaka().current_phase() == osaka::game::RoutinePhase::Enter);
    bool saw_loop = false;
    bool saw_exit = false;
    bool all_koshi_finite = true;
    for (int i = 0; i < 4000 && session.osaka().completed_routines() < 1u; ++i) {
        session.update(0.05f, room_scene, &audio);
        if (session.osaka().current_phase() == osaka::game::RoutinePhase::Loop) {
            saw_loop = true;
        } else if (session.osaka().current_phase() == osaka::game::RoutinePhase::Exit) {
            saw_exit = true;
        }
        if (!vec3_finite(session.osaka().koshi_world_position())) {
            all_koshi_finite = false;
            break;
        }
    }
    check(saw_enter && saw_loop && saw_exit, "chair routine visited Enter -> Loop -> Exit phases");
    check(all_koshi_finite, "koshi world position remains finite throughout chair routine");
    check(session.osaka().completed_routines() >= 1u,
          "Osaka FSM completed at least 1 full Enter->Loop->Exit routine");

    // Verify authentic walk-between-furniture locomotion (no teleportation between TV -> senpuki -> chair).
    {
        session.inventory().set_owned("kotatsu", true);
        check(session.osaka().start_routine("watchTV", &audio, /*immediate=*/true, true),
              "snap to watchTV for locomotion test");
        const auto start_tv = session.osaka().koshi_world_position();
        check(session.osaka().start_routine("senpuki", &audio, /*immediate=*/false, true),
              "transition watchTV -> senpuki with walking");
        check(session.osaka().current_phase() == osaka::game::RoutinePhase::WalkTo,
              "watchTV -> senpuki enters WalkTo phase instead of teleporting");

        float max_step_xz = 0.0f;
        auto prev_pos = start_tv;
        bool reached_senpuki_enter = false;
        for (int i = 0; i < 600; ++i) {
            session.update(1.0f / 30.0f, room_scene, &audio);
            const auto p = session.osaka().koshi_world_position();
            const float step = std::hypot(p.x - prev_pos.x, p.z - prev_pos.z);
            max_step_xz = std::max(max_step_xz, step);
            prev_pos = p;
            if (session.osaka().current_phase() == osaka::game::RoutinePhase::Enter) {
                reached_senpuki_enter = true;
                break;
            }
        }
        check(reached_senpuki_enter, "Osaka walked to senpuki and entered OSAKASENPUKION00");
        check(max_step_xz < 20.0f,
              "watchTV -> senpuki walk has continuous XZ motion (<20 u/frame, zero teleport)");

        // Walk across room from senpuki (55, 260) around kotatsu to chair (-285, 0).
        check(session.osaka().start_routine("chair", &audio, /*immediate=*/false, true),
              "transition senpuki -> chair with walking");
        check(session.osaka().current_phase() == osaka::game::RoutinePhase::WalkTo,
              "senpuki -> chair enters WalkTo phase");
        float max_step_chair = 0.0f;
        prev_pos = session.osaka().koshi_world_position();
        bool reached_chair_enter = false;
        for (int i = 0; i < 900; ++i) {
            session.update(1.0f / 30.0f, room_scene, &audio);
            const auto p = session.osaka().koshi_world_position();
            const float step = std::hypot(p.x - prev_pos.x, p.z - prev_pos.z);
            max_step_chair = std::max(max_step_chair, step);
            prev_pos = p;
            if (session.osaka().current_phase() == osaka::game::RoutinePhase::Enter) {
                reached_chair_enter = true;
                break;
            }
        }
        check(reached_chair_enter, "Osaka walked around kotatsu to chair and entered OSAKACHAIRDOWN00");
        check(max_step_chair < 20.0f,
              "senpuki -> chair walk has continuous XZ motion (<20 u/frame, zero teleport)");

        // Verify segway Enter->Loop->Exit has zero 427-unit teleport to origin.
        session.inventory().set_owned("segway", true);
        check(session.osaka().start_routine("segway", &audio, /*immediate=*/true, true),
              "start segway routine for continuity test");
        float max_seg_step = 0.0f;
        prev_pos = session.osaka().koshi_world_position();
        bool saw_seg_loop = false;
        bool saw_seg_exit = false;
        for (int i = 0; i < 1800 && !(saw_seg_loop && saw_seg_exit); ++i) {
            session.update(1.0f / 30.0f, room_scene, &audio);
            const auto p = session.osaka().koshi_world_position();
            const float step = std::hypot(p.x - prev_pos.x, p.z - prev_pos.z);
            max_seg_step = std::max(max_seg_step, step);
            prev_pos = p;
            if (session.osaka().current_phase() == osaka::game::RoutinePhase::Loop) {
                saw_seg_loop = true;
            } else if (saw_seg_loop &&
                       session.osaka().current_phase() == osaka::game::RoutinePhase::Exit) {
                saw_seg_exit = true;
            }
        }
        check(saw_seg_loop && saw_seg_exit, "segway visited Enter -> Loop -> Exit");
        check(max_seg_step < 35.0f,
              "segway Enter->Loop->Exit stays anchored at segwayInit (zero 427-unit teleport)");
    }

    // Verify door outing (Enter OSAKADOOROUT00 -> Away hidden -> Loop OSAKADOORIN00 visible).
    {
        check(session.osaka().start_routine("door", &audio, /*immediate=*/true, true),
              "start door outing routine");
        bool saw_away = false;
        bool returned_visible = false;
        for (int i = 0; i < 900; ++i) {
            session.update(0.05f, room_scene, &audio);
            if (session.osaka().current_phase() == osaka::game::RoutinePhase::Away &&
                !session.osaka().is_visible()) {
                saw_away = true;
            }
            if (saw_away && session.osaka().current_phase() == osaka::game::RoutinePhase::Loop &&
                session.osaka().is_visible()) {
                returned_visible = true;
                break;
            }
        }
        check(saw_away && returned_visible,
              "door routine transitions Enter -> Away (hidden) -> Loop (visible return)");
    }

    // Verify authentic wakeup allowance (+5000 YEN matching Osaka_OnStateCommit VA 0x0044BF80).
    {
        session.shop().set_yen_per_second(0.0f);
        const int32_t yen_before_sleep = session.inventory().money();
        const uint32_t done_before = session.osaka().completed_routines();
        check(session.osaka().start_routine("sleep", &audio, /*immediate=*/true, true),
              "start sleep routine for wakeup allowance test");
        for (int i = 0; i < 4000 && session.osaka().completed_routines() == done_before; ++i) {
            session.update(0.05f, room_scene, &audio);
        }
        check(session.osaka().completed_routines() > done_before, "sleep routine completed");
        check(session.inventory().money() ==
                  yen_before_sleep + osaka::game::OsakaController::kWakeupAllowanceYen,
              "completing sleep awards authentic +5000 YEN wakeup allowance");
    }

    // Trigger TSU_HANTV broadcast, verify Osaka pauses, purchase item, save to tmp_dir, reload.
    check(session.trigger_shop_broadcast(&audio), "trigger_shop_broadcast opens offer");
    check(session.shop().is_active(), "shop is active after trigger");
    const auto* offered = session.shop().current_offer();
    check(offered != nullptr, "active shop offer is non-null");
    const float frame_before_pause = session.osaka().current_anim_frame();
    session.update(0.1f, room_scene, &audio);
    check(session.osaka().current_anim_frame() == frame_before_pause,
          "Osaka FSM pauses while TSU_HANTV broadcast is active");

    if (offered) {
        session.inventory().set_money(offered->price + 2000);
        const auto buy_res = session.shop().purchase_current_offer(session.inventory(), &audio);
        check(buy_res == osaka::game::PurchaseResult::Ok, "purchased active TSU_HANTV offer");
        check(session.inventory().is_owned(offered->id), "purchased item unlocked in inventory");
        check(session.inventory().money() == 2000, "remaining money is 2000 after purchase");

        check(session.save_progress(data_dir, tmp_dir, &camera, &err),
              "save_progress writes updated tsu_han.dat into tmp_dir");
        check(fs::exists(tmp_dir / "tsu_han.dat"), "tmp_dir/tsu_han.dat created");

        osaka::game::GameSession reloaded_session;
        check(reloaded_session.load_progress(data_dir, tmp_dir, cfg, nullptr, &err),
              "reload saved progress from tmp_dir");
        check(reloaded_session.inventory().is_owned(offered->id),
              "reloaded save preserves unlocked item");
        check(reloaded_session.inventory().money() == 2000,
              "reloaded save preserves updated money");
    }

    // Verify buying a RoomItem via TSU_HANTV makes it appear immediately in RoomPropsManager and persist.
    {
        session.shop().dismiss_broadcast(nullptr);
        session.inventory().set_owned("senpuki", false);
        props.update(session.inventory(), session.osaka());
        check(!props.find_prop("senpuki")->visible_now, "unowned senpuki hidden before TV purchase");

        const auto* senpuki_def = osaka::game::find_item_def("senpuki");
        session.inventory().set_money(senpuki_def->price + 500);
        check(session.shop().start_broadcast(senpuki_def, session.inventory().money(), &audio),
              "start TV broadcast for senpuki");
        check(session.shop().purchase_current_offer(session.inventory(), &audio) ==
                  osaka::game::PurchaseResult::Ok,
              "purchase senpuki via TSU_HANTV");
        props.update(session.inventory(), session.osaka());
        check(props.find_prop("senpuki")->visible_now,
              "purchased senpuki appears immediately in room");
        check(session.save_progress(data_dir, tmp_dir, &camera, &err),
              "save progress after purchasing senpuki");
        osaka::game::GameSession reloaded_s;
        check(reloaded_s.load_progress(data_dir, tmp_dir, cfg, nullptr, &err) &&
                  reloaded_s.inventory().is_owned("senpuki"),
              "purchased senpuki persists after reloading tsu_han.dat");
    }

    // Dismiss/settle shop, then unlock all 84 non-ending items and trigger Ending Sequence.
    session.shop().dismiss_broadcast(nullptr);
    for (const auto& def : cat) {
        session.inventory().set_owned(def.id, def.category != osaka::game::ItemCategory::Ending);
    }
    session.inventory().set_money(10000);

    check(session.trigger_shop_broadcast(&audio), "trigger ending shop broadcast");
    check(session.shop().is_ending_offer(), "shop broadcast is ending offer when 84/84 owned");
    check(session.shop().current_offer() != nullptr &&
              std::string_view(session.shop().current_offer()->id) == "ending",
          "shop offer ID is 'ending'");

    const auto end_buy = session.shop().purchase_current_offer(session.inventory(), &audio);
    check(end_buy == osaka::game::PurchaseResult::TriggeredEnding,
          "purchasing 'ending' returns TriggeredEnding");

    // Next session.update() starts EndingSequence, cleanly dismisses shop, & loads ed_mix_master.wav.
    session.update(1.0f / 30.0f, room_scene, &audio);
    check(session.ending().is_active(), "EndingSequence automatically activates after purchase");
    check(!session.shop().is_active(), "TSU_HANTV overlay dismissed cleanly when Ending starts");
    check(audio.is_ending_loaded(), "ed_mix_master.wav loaded on demand from sound01.bin");

    // Verify ENDROLL texture overrides (VA 0x0041B4F0) and orthographic NDC frustum projection.
    {
        osaka::render::HgGpuModel end_gpu_mock;
        osaka::game::EndingSequence::apply_gpu_texture_overrides(end_gpu_mock);
        check(end_gpu_mock.resolve_texture_filename(
                  session.ending().endroll_scene(), "dummy_end_congratulations") ==
                  "end_congratulations.tga",
              "ENDROLL overrides dummy_end_congratulations -> end_congratulations.tga");
        check(end_gpu_mock.resolve_texture_filename(
                  session.ending().endroll_scene(), "dummy_end_staff1") == "end_staff1.tga",
              "ENDROLL overrides dummy_end_staff1 -> end_staff1.tga");
        auto& es = session.ending().endroll_scene();
        es.update_world_matrices(osaka::game::EndingSequence::compute_root_matrix(640, 640));
        const auto evp = osaka::game::EndingSequence::compute_ui_view_proj(640, 640);
        const auto bg_b = project_scene_ndc(es, evp, "backgroundEndRollShape");
        check(bg_b.inside_frustum(),
              "ENDROLL backgroundEndRollShape projects strictly inside NDC [-1,1]");
    }

    for (int i = 0; i < 30; ++i) {
        session.update(1.0f / 30.0f, room_scene, &audio);
    }
    check(session.ending().elapsed_seconds() > 0.5f, "EndingSequence advances elapsed time");

    session.ending().stop(&audio);
    check(!session.ending().is_active(), "EndingSequence stops cleanly");
    check(!audio.is_ending_loaded(), "ed_mix_master.wav unloaded on EndingSequence::stop");

    // Verify ClearMode=1 resets progress cleanly.
    cfg.clear_mode = 1;
    check(session.load_progress(data_dir, tmp_dir, cfg, nullptr, &err),
          "load_progress with ClearMode=1 succeeds");
    check(!session.inventory().is_owned("ending"), "ClearMode=1 clears ending unlock");
    check(session.inventory().unlocked_count() < 10u, "ClearMode=1 resets to starter items");
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path data_dir;
    fs::path tmp_dir;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--data-dir") == 0 && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--tmp-dir") == 0 && i + 1 < argc) {
            tmp_dir = argv[++i];
        }
    }

    if (data_dir.empty()) {
        test_catalog_and_inventory_unit();
        test_shop_and_time_unit();
    } else {
        if (tmp_dir.empty()) {
            tmp_dir = fs::temp_directory_path() / "osaka_test_game_tmp";
        }
        test_full_loop_with_assets(data_dir, tmp_dir);
    }

    if (g_failures > 0) {
        std::fprintf(stderr, "test_game finished with %d failure(s).\n", g_failures);
        return 1;
    }
    std::printf("test_game passed.\n");
    return 0;
}
