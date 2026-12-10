#include "game/item_catalog.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace osaka::game {

namespace {

// Exact 85 items matching Osaka Simulator FINAL/tsu_han.dat in alphabetical order.
// Every accessory_node, outfit_model, outfit_tex, room_model, tv_item_tex, and cloth_sprite_tex
// is verified verbatim against model00.bin, model04.bin, texture01.bin, and texture04.bin.
constexpr ItemDef kItemCatalog[85] = {
    {"akazukinCap",      "Akazukin Cap",        ItemCategory::Accessory, 1200, nullptr, nullptr, nullptr, nullptr, "capAkazukin",      nullptr,              nullptr,                nullptr,          "tv_item85_capAkazukin.tga",    nullptr},
    {"alianCap",         "Alien Cap",           ItemCategory::Accessory, 1500, nullptr, nullptr, nullptr, nullptr, "capAlian",         nullptr,              nullptr,                nullptr,          "tv_item41_capAlian.tga",       nullptr},
    {"antenaCap",        "Antenna Cap",         ItemCategory::Accessory, 1200, nullptr, nullptr, nullptr, nullptr, "capAntena",        nullptr,              nullptr,                nullptr,          "tv_item86_capAntena.tga",      nullptr},
    {"aoringoCap",       "Aoringo Cap",         ItemCategory::Accessory, 1400, nullptr, nullptr, nullptr, nullptr, "capAoringo",       nullptr,              nullptr,                nullptr,          "tv_item58_capAoringo.tga",     nullptr},
    {"asukaMimi",        "Asuka Ears",          ItemCategory::Accessory, 1800, nullptr, nullptr, nullptr, nullptr, "mimiAsuka",        nullptr,              nullptr,                nullptr,          "tv_item17_mimiAsuka.tga",      nullptr},
    {"bodyBlade",        "Body Blade",          ItemCategory::RoomItem,  4800, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "BODYBLADE",      "tv_item02_bodyBlade.tga",      nullptr},
    {"bodyVac",          "Body Vacuum",         ItemCategory::RoomItem,  4200, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "BODYVAC",        "tv_item05_houkyou.tga",        nullptr},
    {"bodyVibrator",     "Belt Vibrator",       ItemCategory::RoomItem,  3800, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "BELTVIBRATOR",   "tv_item19_buruburu.tga",       nullptr},
    {"chair",            "Chair",               ItemCategory::RoomItem,  1500, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "CHAIR",          "tv_item01_kotatsu.tga",        nullptr},
    {"chiyoCap",         "Chiyo Cap",           ItemCategory::Accessory, 1800, nullptr, nullptr, nullptr, nullptr, "capChiyoPapa",     nullptr,              nullptr,                nullptr,          "tv_item37_capChiyopapa.tga",   nullptr},
    {"chiyoMimi",        "Chiyo Pigtails",      ItemCategory::Accessory, 2000, nullptr, nullptr, nullptr, nullptr, "osageChiyo",       nullptr,              nullptr,                nullptr,          "tv_item30_osageChiyo.tga",     nullptr},
    {"chuchu",           "Tutu Outfit",         ItemCategory::Outfit,    3200, "osaka_skinBodyChuchu.tga",       "osaka_skinArm.tga",            "osaka_legChuchu.tga",         "osaka_skinNeck.tga",            nullptr, "CHUCHU",            "clothChuchu.tga",      nullptr, "tv_item72_chuchu.tga",         "clothR_chuchu.tga"},
    {"clothAzmanga",     "Azumanga Uniform",    ItemCategory::Outfit,    2800, "osaka_skinAzmanga.tga",          "osaka_armAzmanga.tga",         "osaka_legAzmanga.tga",        "osaka_skinNeck.tga",            nullptr, "MINISKIRT",         "clothAzmanga.tga",     nullptr, "tv_item69_azmanga.tga",        "clothR_azmanga.tga"},
    {"clothBlue",        "Blue Dress",          ItemCategory::Outfit,    2200, "osaka_skinBody.tga",             "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "DYNAMICSCLOTHBLUE", "clothBlue.tga",        nullptr, "tv_item57_blueCloth.tga",      "clothR_clothBlue.tga"},
    {"clothCheerLeader", "Cheerleader",         ItemCategory::Outfit,    3500, "osaka_skinCheerLeader.tga",      "osaka_armCheerLeader.tga",     "osaka_legCheerLeader.tga",    "osaka_neckCheerLeader.tga",     nullptr, "MINISKIRT",         "clothCheerLeader.tga", nullptr, "tv_item66_cheerLeader.tga",    "clothR_cheerLeader.tga"},
    {"clothDefault",     "Default Outfit",      ItemCategory::Outfit,       0, "osaka_skinBody.tga",             "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "CLOTH",             nullptr,                nullptr, "tv_item57_blueCloth.tga",      "clothR_clothPink.tga"},
    {"clothHatan",       "Hatan Outfit",        ItemCategory::Outfit,    3000, "osaka_skinHatan.tga",            "osaka_armHatan.tga",           "osaka_legHatan.tga",          "osaka_neckHatan.tga",           nullptr, "MINISKIRT",         "clothHatan.tga",       nullptr, "tv_item68_hatan.tga",          "clothR_hatan.tga"},
    {"clothPink",        "Pink Dress",          ItemCategory::Outfit,    2200, "osaka_skinBody.tga",             "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "DYNAMICSCLOTHPINK", "clothPink.tga",        nullptr, "tv_item59_orangeCloth.tga",    "clothR_clothPink.tga"},
    {"clothPink2",       "Orange Dress",        ItemCategory::Outfit,    2400, "osaka_skinBody.tga",             "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "DYNAMICSCLOTHPINK", "clothOrange.tga",      nullptr, "tv_item59_orangeCloth.tga",    "clothR_clothOrange.tga"},
    {"clothTrainingA",   "Gym Uniform A",       ItemCategory::Outfit,    2600, "osaka_skinBodyTrainingA.tga",    "osaka_armTrainingA.tga",       "osaka_legTrainingApsd.tga",   "osaka_neckTrainingA.tga",       nullptr, nullptr,             nullptr,                nullptr, "tv_item76_trainingA.tga",      "clothR_trainingA.tga"},
    {"clothTrainingB",   "Gym Uniform B",       ItemCategory::Outfit,    2600, "osaka_skinBodyTrainingB.tga",    "osaka_armTrainingB.tga",       "osaka_legTrainingBpsd.tga",   "osaka_neckTrainingB.tga",       nullptr, nullptr,             nullptr,                nullptr, "tv_item77_trainingB.tga",      "clothR_trainingB.tga"},
    {"clothYamayuri",    "Yamayuri Uniform",    ItemCategory::Outfit,    3000, "osaka_skinYamayuri.tga",         "osaka_armYamayuri.tga",        "osaka_legYamayuri.tga",       "osaka_skinNeck.tga",            nullptr, "TIGHTSKIRT",        "clothYamayuri.tga",    nullptr, "tv_item67_lilian.tga",         "clothR_yamayuri.tga"},
    {"conga",            "Conga Drums",         ItemCategory::RoomItem,  2800, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "CONGA",          "tv_item33_conga.tga",          nullptr},
    {"diabolos",         "Diabolo",             ItemCategory::RoomItem,  2400, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "DIABOLOS",       "tv_item93_diabolos.tga",       nullptr},
    {"domohornWinkle",   "Domohorn Wrinkle",    ItemCategory::RoomItem,  2000, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "DOMOHORNWINKLE", "tv_item03_domoho.tga",         nullptr},
    {"door",             "Room Door",           ItemCategory::RoomItem,  1000, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "DOOR",           "tv_item01_kotatsu.tga",        nullptr},
    {"ending",           "Grand Finale",        ItemCategory::Ending,    5000, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                nullptr,          "tv_item01_kotatsu.tga",        nullptr},
    {"etona",            "Etna Outfit",         ItemCategory::Outfit,    4000, "osaka_skinBody.tga",             "osaka_armEtona.tga",           "osaka_legEtona.tga",          "osaka_neckEtona.tga",           nullptr, "ETONADRESS",        "clothEtona.tga",       nullptr, "tv_item71_etonaDress.tga",     "clothR_etonaDress.tga"},
    {"etonaBraceletL",   "Etna Bracelet L",     ItemCategory::Accessory, 1200, nullptr, nullptr, nullptr, nullptr, "etonaBraceletL",   nullptr,              nullptr,                nullptr,          "tv_item83_etonaBracelet.tga",  nullptr},
    {"etonaBraceletR",   "Etna Bracelet R",     ItemCategory::Accessory, 1200, nullptr, nullptr, nullptr, nullptr, "etonaBraceletR",   nullptr,              nullptr,                nullptr,          "tv_item95_etonaBracelet2.tga", nullptr},
    {"etonaKubiwa",      "Etna Choker",         ItemCategory::Accessory, 1400, nullptr, nullptr, nullptr, nullptr, "etonaKubiwa",      nullptr,              nullptr,                nullptr,          "tv_item84_etonaKubiwa.tga",    nullptr},
    {"etonaOsage",       "Etna Pigtails",       ItemCategory::Accessory, 1800, nullptr, nullptr, nullptr, nullptr, "osageEtona",       nullptr,              nullptr,                nullptr,          "tv_item91_etonaOsage.tga",     nullptr},
    {"etonaWing",        "Etna Wings",          ItemCategory::Accessory, 2500, nullptr, nullptr, nullptr, nullptr, "etonaWing",        nullptr,              nullptr,                nullptr,          "tv_item82_etonaWing.tga",      nullptr},
    {"flypanB",          "Frying Pan",          ItemCategory::RoomItem,  1800, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "FLYPANB",        "tv_item29_flypanB.tga",        nullptr},
    {"furin",            "Wind Chime",          ItemCategory::RoomItem,  1600, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "FURIN",          "tv_item45_furin.tga",          nullptr},
    {"greenCap",         "Green Cap",           ItemCategory::Accessory, 1200, nullptr, nullptr, nullptr, nullptr, "capGreenBeret",    nullptr,              nullptr,                nullptr,          "tv_item60_capGreenBeret.tga",  nullptr},
    {"haibane",          "Haibane Wings",       ItemCategory::Accessory, 3600, nullptr, nullptr, nullptr, nullptr, "angelWing",        nullptr,              nullptr,                nullptr,          "tv_item26_angelWing.tga",      nullptr},
    {"haibaneRing",      "Haibane Halo",        ItemCategory::Accessory, 2200, nullptr, nullptr, nullptr, nullptr, "angelRing",        nullptr,              nullptr,                nullptr,          "tv_item25_angelRing.tga",      nullptr},
    {"helmetCap",        "Helmet",              ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "capHelmet",        nullptr,              nullptr,                nullptr,          "tv_item44_capHelmet.tga",      nullptr},
    {"henshinBelt",      "Henshin Belt",        ItemCategory::Accessory, 2400, nullptr, nullptr, nullptr, nullptr, "henshinBelt",      nullptr,              nullptr,                nullptr,          "tv_item81_henshinBelt.tga",    nullptr},
    {"houchou",          "Kitchen Knife",       ItemCategory::RoomItem,  2200, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "HOUCHOU",        "tv_item28_houchou.tga",        nullptr},
    {"iceCream",         "Ice Cream",           ItemCategory::RoomItem,  1200, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "ICECREAM",       "tv_item51_iceCream.tga",       nullptr},
    {"jazi",             "Tracksuit Red",       ItemCategory::Outfit,    2600, "osaka_skinBody.tga",             "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "NAGASODE",          "jazi.tga",             nullptr, "tv_item64_jaziRed.tga",        "clothR_jaziRed.tga"},
    {"jaziYellow",       "Tracksuit Yellow",    ItemCategory::Outfit,    2600, "osaka_skinBody.tga",             "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "NAGASODE",          "jaziYellow.tga",       nullptr, "tv_item65_jaziYellow.tga",     "clothR_jajiYellow.tga"},
    {"kitarouCap",       "Kitarou Hair",        ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "kitarou",          nullptr,              nullptr,                nullptr,          "tv_item20_kitarou.tga",        nullptr},
    {"kosmosCap",        "KOS-MOS Visor",       ItemCategory::Accessory, 2400, nullptr, nullptr, nullptr, nullptr, "capKosmos",        nullptr,              nullptr,                nullptr,          "tv_item90_capKosmos.tga",      nullptr},
    {"kotatsu",          "Kotatsu Table",       ItemCategory::RoomItem,  2500, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "KOTATSU",        "tv_item01_kotatsu.tga",        nullptr},
    {"kumaMimi",         "Bear Ears",           ItemCategory::Accessory, 1400, nullptr, nullptr, nullptr, nullptr, "mimi_kumaMimi",    nullptr,              nullptr,                nullptr,          "tv_item15_mimiKuma.tga",       nullptr},
    {"kurobuchiMegane",  "Black Glasses",       ItemCategory::Accessory, 1400, nullptr, nullptr, nullptr, nullptr, "glass_kurobuchi",  nullptr,              nullptr,                nullptr,          "tv_item13_kurobuchi.tga",      nullptr},
    {"leotard",          "Leotard",             ItemCategory::Outfit,    3200, "osaka_skinBodyLeotard.tga",      "osaka_skinArm.tga",            "osaka_legLeotard.tga",        "osaka_skinNeck.tga",            nullptr, nullptr,             nullptr,                nullptr, "tv_item73_leotard.tga",        "clothR_leotard.tga"},
    {"lightSaber",       "Lightsaber",          ItemCategory::RoomItem,  5000, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "LIGHTSABER",     "tv_item07_lightSaver.tga",     nullptr},
    {"maidCap",          "Maid Headband",       ItemCategory::Accessory, 1800, nullptr, nullptr, nullptr, nullptr, "cap_Maid",         nullptr,              nullptr,                nullptr,          "tv_item12_capMaid.tga",        nullptr},
    {"milk",             "Milk Carton",         ItemCategory::RoomItem,  1000, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "MILK",           "tv_item53_milk.tga",           nullptr},
    {"momo",             "Momo Outfit",         ItemCategory::Outfit,    3200, "osaka_skinMomo.tga",             "osaka_armMomo.tga",            "osaka_legMomo.tga",           "osaka_neckMomo.tga",            nullptr, "TIGHTSKIRT",        "clothMomo.tga",        nullptr, "tv_item70_momoDress.tga",      "clothR_momo.tga"},
    {"momoMimi",         "Momo Ears",           ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "mimiMomo",         nullptr,              nullptr,                nullptr,          "tv_item89_capMomo.tga",        nullptr},
    {"mugiwaraCap",      "Straw Hat",           ItemCategory::Accessory, 1500, nullptr, nullptr, nullptr, nullptr, "cap_Mugiwara",     nullptr,              nullptr,                nullptr,          "tv_item10_capMugiwara.tga",    nullptr},
    {"multiMimi",        "Multi Ears",          ItemCategory::Accessory, 1800, nullptr, nullptr, nullptr, nullptr, "multiSensor2",     nullptr,              nullptr,                nullptr,          "tv_item24_multiSensor.tga",    nullptr},
    {"nekoMimi",         "Cat Ears",            ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "mimi_nekoMimi",    nullptr,              nullptr,                nullptr,          "tv_item14_mimiNeko.tga",       nullptr},
    {"nekoShippo",       "Cat Tail",            ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "sippo_neko",       nullptr,              nullptr,                nullptr,          "tv_item18_tailNeko.tga",       nullptr},
    {"nenekoCap",        "Neneko Cap",          ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "capNeneko",        nullptr,              nullptr,                nullptr,          "tv_item40_capNeneko.tga",      nullptr},
    {"nurseCap",         "Nurse Cap",           ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "cap_Nurse",        nullptr,              nullptr,                nullptr,          "tv_item11_capNurse.tga",       nullptr},
    {"osageCap",         "Pigtails Cap",        ItemCategory::Accessory, 1500, nullptr, nullptr, nullptr, nullptr, "osageSpin",        nullptr,              nullptr,                nullptr,          "tv_item43_osageSpin.tga",      nullptr},
    {"otama",            "Ladle",               ItemCategory::RoomItem,  1400, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "OTAMA",          "tv_item35_otama.tga",          nullptr},
    {"pajamaOrange",     "Orange Pajamas",      ItemCategory::Outfit,    2400, "osaka_skinBody.tga",             "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "NAGASODE",          "pajamaOrange.tga",     nullptr, "tv_item63_pajamaOrange.tga",   "clothR_pajamaOrange.tga"},
    {"papaMakura",       "Chiyo-Chichi Pillow", ItemCategory::RoomItem,  2400, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "PAPAMAKURA",     "tv_item06_sutekiMakura.tga",   nullptr},
    {"punchingBag",      "Punching Bag",        ItemCategory::RoomItem,  3600, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "PUNCHINGBAG",    "tv_item04_punchingBag.tga",    nullptr},
    {"reiMimi",          "Rei Hairclips",       ItemCategory::Accessory, 1800, nullptr, nullptr, nullptr, nullptr, "mimiRei",          nullptr,              nullptr,                nullptr,          "tv_item88_mimiAyanami.tga",    nullptr},
    {"reizouko",         "Refrigerator",        ItemCategory::RoomItem,  3800, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "REIZOUKO",       "tv_item46_reizouko.tga",       nullptr},
    {"ribbonDeFronCap",  "Ribbon Cap",          ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "capRibbonDeFron",  nullptr,              nullptr,                nullptr,          "tv_item92_ribbonDeFron.tga",   nullptr},
    {"saruMimi",         "Monkey Ears",         ItemCategory::Accessory, 1400, nullptr, nullptr, nullptr, nullptr, "mimiSaru",         nullptr,              nullptr,                nullptr,          "tv_item38_mimiSaru.tga",       nullptr},
    {"saruShippo",       "Monkey Tail",         ItemCategory::Accessory, 1400, nullptr, nullptr, nullptr, nullptr, "sippoSaru",        nullptr,              nullptr,                nullptr,          "tv_item39_sippoSaru.tga",      nullptr},
    {"segway",           "Segway",              ItemCategory::RoomItem,  5500, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "SEGWAY",         "tv_item08_ginger.tga",         nullptr},
    {"senpuki",          "Electric Fan",        ItemCategory::RoomItem,  2800, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "SENPUKI",        "tv_item47_senpuki.tga",        nullptr},
    {"shampooCap",       "Shampoo Hat",         ItemCategory::Accessory, 1200, nullptr, nullptr, nullptr, nullptr, "shampooHat",       nullptr,              nullptr,                nullptr,          "tv_item22_shampooHat.tga",     nullptr},
    {"starMegane",       "Star Glasses",        ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "glassStar",        nullptr,              nullptr,                nullptr,          "tv_item23_glassStar.tga",      nullptr},
    {"summerCap",        "Summer Hat",          ItemCategory::Accessory, 1400, nullptr, nullptr, nullptr, nullptr, "capSummer",        nullptr,              nullptr,                nullptr,          "tv_item42_capSummer.tga",      nullptr},
    {"swim",             "School Swimsuit",     ItemCategory::Outfit,    2800, "osaka_skinBodySwim.tga",         "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "KATAHIMO",          "osaka_skinBodySwim.tga", nullptr, "tv_item79_swimSchool.tga",   "clothR_swimSchool.tga"},
    {"swimNoSholder1",   "Swimsuit NS1",        ItemCategory::Outfit,    3000, "osaka_skinBodySwimNS1.tga",      "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, nullptr,             nullptr,                nullptr, "tv_item75_swimBikiniA.tga",    "clothR_swimBikiniA.tga"},
    {"swimNoSholder2",   "Swimsuit NS2",        ItemCategory::Outfit,    3000, "osaka_skinBodySwimNS2.tga",      "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, nullptr,             nullptr,                nullptr, "tv_item78_swimBikiniB.tga",    "clothR_swimBikiniB.tga"},
    {"swimSholder1",     "Swimsuit S1",         ItemCategory::Outfit,    3000, "osaka_skinBodySwimSholder1.tga", "osaka_skinArm.tga",            "osaka_legSwimSholder1.tga",   "osaka_skinNeck.tga",            nullptr, "KATAHIMO",          "osaka_skinBodySwimSholder1.tga", nullptr, "tv_item74_swimOnpieceA.tga", "clothR_swimWanpiA.tga"},
    {"swimSholder2",     "Swimsuit S2",         ItemCategory::Outfit,    3000, "osaka_skinBodySwimSholder2.tga", "osaka_skinArm.tga",            "osaka_skinLeg.tga",           "osaka_skinNeck.tga",            nullptr, "KATAHIMO",          "osaka_skinBodySwimSholder2.tga", nullptr, "tv_item61_swimSeparate.tga", "clothR_swimBikiniA.tga"},
    {"teleporter",       "Teleporter",          ItemCategory::RoomItem,  6000, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "TELEPORTER",     "tv_item27_teleporter.tga",     nullptr},
    {"tv",               "Television",          ItemCategory::RoomItem,  2000, nullptr, nullptr, nullptr, nullptr, nullptr,            nullptr,              nullptr,                "TV",             "tv_item01_kotatsu.tga",        nullptr},
    {"usaMimi",          "Bunny Ears",          ItemCategory::Accessory, 1600, nullptr, nullptr, nullptr, nullptr, "mimi_usaMimi",     nullptr,              nullptr,                nullptr,          "tv_item16_mimiUsa.tga",        nullptr},
    {"witchCap",         "Witch Hat",           ItemCategory::Accessory, 1800, nullptr, nullptr, nullptr, nullptr, "capWitch",         nullptr,              nullptr,                nullptr,          "tv_item87_capWitch.tga",       nullptr},
};

} // namespace

std::span<const ItemDef> item_catalog() {
    return std::span<const ItemDef>(kItemCatalog);
}

const ItemDef* find_item_def(std::string_view id) {
    for (const auto& def : kItemCatalog) {
        if (def.id == id) {
            return &def;
        }
    }
    return nullptr;
}

void hide_all_accessory_nodes(osaka::render::HgSceneState& osaka_scene) {
    // Matches Osaka_HideAllAccessories (VA 0x0044CA50): keep container transforms visible,
    // hide every individual accessory mesh/transform node so none start visible or stack.
    osaka_scene.set_node_visible_override("headAcce", true);
    osaka_scene.set_node_visible_override("muneAcce", true);
    osaka_scene.set_node_visible_override("koshiAcce", true);
    osaka_scene.set_node_visible_override("osageChiyoR", false);
    osaka_scene.set_node_visible_override("osageChiyoL", false);
    osaka_scene.set_node_visible_override("capNeneko", false);
    osaka_scene.set_node_visible_override("angelWing", false);
    for (const auto& def : kItemCatalog) {
        if (def.accessory_node != nullptr) {
            osaka_scene.set_node_visible_override(def.accessory_node, false);
        }
    }
}

bool is_dynamic_cloth_outfit(const ItemDef* outfit) {
    if (outfit == nullptr || outfit->outfit_model == nullptr) {
        return false;
    }
    const std::string_view key(outfit->outfit_model);
    return key == "DYNAMICSCLOTHPINK" || key == "DYNAMICSCLOTHBLUE";
}

InventoryState::InventoryState() : counts_(85u, 0) {
    reset_new_game();
}

int InventoryState::find_index(std::string_view id) const {
    for (size_t i = 0; i < 85u; ++i) {
        if (kItemCatalog[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void InventoryState::reset_new_game() {
    std::fill(counts_.begin(), counts_.end(), 0);
    money_ = 1000;
    // Starter essentials matching fresh Osaka Simulator boot.
    set_owned("chair", true);
    set_owned("clothDefault", true);
    set_owned("clothPink", true);
    set_owned("door", true);
    set_owned("tv", true);

    equipped_outfit_idx_ = find_index("clothPink");
    equipped_accessory_idx_ = -1;
}

void InventoryState::load_from_save(const osaka::platform::SaveData& save) {
    std::fill(counts_.begin(), counts_.end(), 0);
    money_ = std::clamp(save.money, 0, 100000000);
    for (const auto& entry : save.items) {
        const int idx = find_index(entry.name);
        if (idx >= 0) {
            counts_[static_cast<size_t>(idx)] = entry.count;
        }
    }
    // Always ensure clothDefault is available as fallback outfit.
    const int def_idx = find_index("clothDefault");
    if (def_idx >= 0 && counts_[static_cast<size_t>(def_idx)] <= 0) {
        counts_[static_cast<size_t>(def_idx)] = 1;
    }

    // Prefer an owned colorful dress/uniform on boot if available (e.g. clothPink).
    equipped_outfit_idx_ = -1;
    const int pink_idx = find_index("clothPink");
    if (pink_idx >= 0 && counts_[static_cast<size_t>(pink_idx)] > 0) {
        equipped_outfit_idx_ = pink_idx;
    } else {
        for (size_t i = 0; i < 85u; ++i) {
            if (kItemCatalog[i].category == ItemCategory::Outfit && counts_[i] > 0) {
                equipped_outfit_idx_ = static_cast<int>(i);
                break;
            }
        }
    }
    equipped_accessory_idx_ = -1;
}

void InventoryState::store_to_save(osaka::platform::SaveData& save) const {
    save.money = money_;
    save.items.clear();
    save.items.reserve(85u);
    for (size_t i = 0; i < 85u; ++i) {
        osaka::platform::SaveItem e;
        e.name = kItemCatalog[i].id;
        e.count = counts_[i];
        save.items.push_back(std::move(e));
    }
}

bool InventoryState::is_owned(std::string_view id) const {
    return item_count(id) > 0;
}

int32_t InventoryState::item_count(std::string_view id) const {
    const int idx = find_index(id);
    if (idx < 0) {
        return 0;
    }
    return counts_[static_cast<size_t>(idx)];
}

bool InventoryState::unlock(std::string_view id) {
    const int idx = find_index(id);
    if (idx < 0) {
        return false;
    }
    const bool newly_unlocked = (counts_[static_cast<size_t>(idx)] <= 0);
    counts_[static_cast<size_t>(idx)] = std::max<int32_t>(1, counts_[static_cast<size_t>(idx)]);
    return newly_unlocked;
}

void InventoryState::set_owned(std::string_view id, bool owned) {
    const int idx = find_index(id);
    if (idx < 0) {
        return;
    }
    counts_[static_cast<size_t>(idx)] = owned ? 1 : 0;
}

void InventoryState::set_money(int32_t yen) {
    money_ = std::clamp(yen, 0, 100000000);
}

void InventoryState::add_money(int32_t delta_yen) {
    const int64_t next = static_cast<int64_t>(money_) + static_cast<int64_t>(delta_yen);
    money_ = static_cast<int32_t>(std::clamp<int64_t>(next, 0, 100000000));
}

bool InventoryState::spend_money(int32_t price) {
    if (price < 0 || money_ < price) {
        return false;
    }
    money_ -= price;
    return true;
}

size_t InventoryState::unlocked_count() const {
    size_t n = 0;
    for (int32_t c : counts_) {
        if (c > 0) {
            ++n;
        }
    }
    return n;
}

float InventoryState::collection_ratio() const {
    if (counts_.empty()) {
        return 0.0f;
    }
    return static_cast<float>(unlocked_count()) / static_cast<float>(counts_.size());
}

const ItemDef* InventoryState::pick_next_shop_offer(std::mt19937& rng) const {
    // Exact logic of Osaka_PickNextShopOffer (VA 0x004452F0):
    // 1. Check if only "ending" remains unowned (all 84 other items owned).
    size_t unowned_non_ending = 0;
    int ending_idx = -1;
    for (size_t i = 0; i < 85u; ++i) {
        if (kItemCatalog[i].category == ItemCategory::Ending) {
            ending_idx = static_cast<int>(i);
        } else if (counts_[i] <= 0) {
            ++unowned_non_ending;
        }
    }
    if (unowned_non_ending == 0 && ending_idx >= 0 &&
        counts_[static_cast<size_t>(ending_idx)] <= 0) {
        return &kItemCatalog[static_cast<size_t>(ending_idx)];
    }

    // 2. Gather affordable unowned non-ending items with 4x weight for RoomItem.
    std::vector<const ItemDef*> pool;
    pool.reserve(256u);
    for (size_t i = 0; i < 85u; ++i) {
        if (counts_[i] > 0 || kItemCatalog[i].category == ItemCategory::Ending) {
            continue;
        }
        if (kItemCatalog[i].price <= money_) {
            const int weight = (kItemCatalog[i].category == ItemCategory::RoomItem) ? 4 : 1;
            for (int w = 0; w < weight; ++w) {
                pool.push_back(&kItemCatalog[i]);
            }
        }
    }

    // 3. Fallback if player cannot afford anything yet: still advertise the cheapest unowned item.
    if (pool.empty()) {
        const ItemDef* cheapest = nullptr;
        for (size_t i = 0; i < 85u; ++i) {
            if (counts_[i] > 0 || kItemCatalog[i].category == ItemCategory::Ending) {
                continue;
            }
            if (!cheapest || kItemCatalog[i].price < cheapest->price) {
                cheapest = &kItemCatalog[i];
            }
        }
        return cheapest;
    }

    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1u);
    return pool[dist(rng)];
}

const ItemDef* InventoryState::equipped_outfit() const {
    if (equipped_outfit_idx_ < 0 || equipped_outfit_idx_ >= 85) {
        return nullptr;
    }
    if (counts_[static_cast<size_t>(equipped_outfit_idx_)] <= 0) {
        return nullptr;
    }
    return &kItemCatalog[static_cast<size_t>(equipped_outfit_idx_)];
}

const ItemDef* InventoryState::equipped_accessory() const {
    if (equipped_accessory_idx_ < 0 || equipped_accessory_idx_ >= 85) {
        return nullptr;
    }
    if (counts_[static_cast<size_t>(equipped_accessory_idx_)] <= 0) {
        return nullptr;
    }
    return &kItemCatalog[static_cast<size_t>(equipped_accessory_idx_)];
}

bool InventoryState::equip_outfit(std::string_view id) {
    const int idx = find_index(id);
    if (idx < 0 || kItemCatalog[static_cast<size_t>(idx)].category != ItemCategory::Outfit ||
        counts_[static_cast<size_t>(idx)] <= 0) {
        return false;
    }
    equipped_outfit_idx_ = idx;
    return true;
}

bool InventoryState::equip_accessory(std::string_view id) {
    if (id.empty()) {
        equipped_accessory_idx_ = -1;
        return true;
    }
    const int idx = find_index(id);
    if (idx < 0 || kItemCatalog[static_cast<size_t>(idx)].category != ItemCategory::Accessory ||
        counts_[static_cast<size_t>(idx)] <= 0) {
        return false;
    }
    equipped_accessory_idx_ = idx;
    return true;
}

const ItemDef* InventoryState::cycle_owned_outfit() {
    for (int step = 1; step <= 85; ++step) {
        const int cand = (std::max(0, equipped_outfit_idx_) + step) % 85;
        if (kItemCatalog[static_cast<size_t>(cand)].category == ItemCategory::Outfit &&
            counts_[static_cast<size_t>(cand)] > 0) {
            equipped_outfit_idx_ = cand;
            return &kItemCatalog[static_cast<size_t>(cand)];
        }
    }
    return equipped_outfit();
}

const ItemDef* InventoryState::cycle_owned_accessory() {
    const int start = equipped_accessory_idx_;
    for (int i = start + 1; i < 85; ++i) {
        if (kItemCatalog[static_cast<size_t>(i)].category == ItemCategory::Accessory &&
            counts_[static_cast<size_t>(i)] > 0) {
            equipped_accessory_idx_ = i;
            return &kItemCatalog[static_cast<size_t>(i)];
        }
    }
    equipped_accessory_idx_ = -1; // Cycle back to "no accessory"
    return nullptr;
}

void InventoryState::apply_equipment_visuals(osaka::render::HgSceneState& osaka_scene,
                                             osaka::render::HgGpuModel* osaka_gpu,
                                             int face_index) const {
    const int clamped_face = std::clamp(face_index, 1, 12);
    char face_tex[32]{};
    std::snprintf(face_tex, sizeof(face_tex), "OSAKA_FACE_%d.tga", clamped_face);

    const ItemDef* outfit = equipped_outfit();
    if (osaka_gpu != nullptr) {
        osaka_gpu->clear_texture_overrides();
        osaka_gpu->set_texture_override("osaka_face", face_tex);
        if (outfit != nullptr) {
            if (outfit->skin_body) osaka_gpu->set_texture_override("osaka_skinBody", outfit->skin_body);
            if (outfit->skin_arm) osaka_gpu->set_texture_override("osaka_skinArm", outfit->skin_arm);
            if (outfit->skin_leg) osaka_gpu->set_texture_override("osaka_skinLeg", outfit->skin_leg);
            if (outfit->skin_neck) osaka_gpu->set_texture_override("osaka_skinNeck", outfit->skin_neck);
        }
    }

    // Hide every individual accessory node first (VA 0x0044CA50), then enable ONLY the
    // currently equipped owned accessory (plus osageChiyoR/L children for chiyoMimi, VA 0x00445630).
    hide_all_accessory_nodes(osaka_scene);

    const ItemDef* acce = equipped_accessory();
    if (acce != nullptr && acce->accessory_node != nullptr && is_owned(acce->id)) {
        osaka_scene.set_node_visible_override(acce->accessory_node, true);
        if (std::string_view(acce->accessory_node) == "osageChiyo") {
            osaka_scene.set_node_visible_override("osageChiyoR", true);
            osaka_scene.set_node_visible_override("osageChiyoL", true);
        }
    }
}

} // namespace osaka::game
