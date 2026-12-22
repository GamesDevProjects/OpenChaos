#include "achievements/achievements.h"
#include "achievements/achievements_backend.h"
#include "achievements/achievements_catalog.h"
#include "achievements/achievements_internal.h"

#include "assets/formats/anim_globals.h" // next_prim_face4
#include "buildings/prim_types.h"        // FACE_FLAG_WMOVE
#include "map/level_pools.h"             // prim_faces4
#include "engine/io/user_data.h"
#include "engine/platform/sdl3_bridge.h" // sdl3_get_ticks
#include "feature_flags.h"
#include "game/game_types.h" // NET_PERSON
#include "things/core/statedef.h" // SUB_STATE_RUNNING_SKID_STOP
#include "missions/eway.h"
#include "missions/eway_globals.h" // EWAY_way, EWAY_way_upto, EWAY_counter
#include "missions/extra_missions.h"
#include "navigation/wmove.h"
#include "navigation/wmove_globals.h" // WMOVE_face, WMOVE_face_upto
#include "things/characters/person.h"
#include "things/characters/person_globals.h" // stat_killed_thug, stat_arrested_thug
#include "things/characters/person_types.h"
#include "things/core/thing.h"
#include "things/core/thing_globals.h"
#include "things/vehicles/vehicle.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace {

// Gameplay thresholds (named constants — derived from engine physics values).
constexpr SLONG GOOMBA_STOMP_MIN_DOWN_DY = -15000;   // collide.cpp::drop_on_heads high-drop threshold
constexpr SLONG IRON_ROPER_MAX_FALL_DY = -30000;     // darci.cpp::damage_person_on_land 250-dmg lethal tier
constexpr SLONG CAR_SURF_MIN_SPEED = 32;             // |VelX| + |VelZ| threshold for moving vehicle roof
constexpr int CAN_JUGGLE_TARGET_HITS = 2;            // Mid-air gun hits before ground bounce
constexpr uint64_t CAN_STEALTH_WINDOW_MS = 15000;    // Max ms between can distraction and stealth KO
constexpr int SLIDE_BOWLING_MIN_ENEMIES = 2;         // Distinct enemies swept in one continuous slide
constexpr int SIDECAR_SCHEMA_VERSION = 1;

// Per-mission designer waypoint IDs (verified against retail GOG .ucm files).
namespace wp {
    // police1
    constexpr SLONG P1_MUGGER_1_ARR = 50;
    constexpr SLONG P1_MUGGER_2_ARR = 122;
    constexpr SLONG P1_MUGGER_3_ARR = 27;
    constexpr SLONG P1_WITNESS_START = 169;
    constexpr SLONG P1_WITNESS_FINALE = 261; // m60: conv_over(250)
    constexpr SLONG P1_PEE_ARRESTED = 242;

    // police2
    constexpr SLONG P2_ALIEN_TALK = 15;
    constexpr SLONG P2_MILES_REWARD = 16;
    constexpr SLONG P2_MUCKY_REVEAL = 30;
    constexpr SLONG P2_MUCKY_RIGHT = 36;
    constexpr SLONG P2_MUCKY_WRONG_1 = 37;
    constexpr SLONG P2_MUCKY_WRONG_2 = 38;

    // police3
    constexpr SLONG P3_PIGEON_RUNNER = 38;
    constexpr SLONG P3_DEEKS_ARRESTED = 35;

    // bball2
    constexpr SLONG BB2_STASH = 466;
    constexpr SLONG BB2_CORPSE = 376;

    // wstores1
    constexpr SLONG WS1_MARY_ARRESTED = 20;
    constexpr SLONG WS1_ALIEN_TALK = 200;

    // e3
    constexpr SLONG E3_JUMPER_NPC = 197;
    constexpr SLONG E3_LIFE_SAVED = 300; // m25: conv_over(299)

    // westcrime1
    constexpr SLONG WC1_SCHWARZ_NPC = 90;
    constexpr SLONG WC1_SCHWARZ_TALK = 146;

    // carbomb1
    constexpr SLONG CB1_TAPE_CONV = 172;
    constexpr SLONG CB1_TAPE_WIN = 211;
    constexpr SLONG CB1_ALIEN_TALK = 213;

    // botanicc
    constexpr SLONG BOT_PLAQUES[6] = { 39, 42, 46, 47, 54, 55 };
    constexpr SLONG BOT_GORDANSKY_ARR = 331;

    // Semtex
    constexpr SLONG SMTX_THUG_NPC = 274;
    constexpr SLONG SMTX_VICTIM_NPC = 348;
    constexpr SLONG SMTX_THUG_KILLED = 97;
    constexpr SLONG SMTX_VICTIM_DEAD = 361;
    constexpr SLONG SMTX_THANK_CONV = 379;
    constexpr SLONG SMTX_DEEKS_NPC = 6;

    // AWOL1
    constexpr SLONG AWOL_KNOCK_RUN = 388;
    constexpr SLONG AWOL_CHALLENGE_PUNK = 227;

    // park2
    constexpr SLONG PARK2_MURDER_SQUAD = 150;
    constexpr SLONG PARK2_FALCON_GROUP = 160;

    // Gordout1
    constexpr SLONG GORD_CIV_NPC = 105;
    constexpr SLONG GORD_CIV_CONV = 106;
    constexpr SLONG GORD_GORDANSKY_ARR = 241;

    // Baalrog3
    constexpr SLONG BAAL_TREASURE_BADGE = 62;

    // Gangorder2
    constexpr SLONG GANG2_ALT_WIN = 56;
    constexpr SLONG GANG2_TARGET_DEAD = 125; // killed(122)

    // testdrive* instructor arrest messages
    constexpr SLONG TD1A_INSTRUCTOR_ARR = 133;
    constexpr SLONG TD2_INSTRUCTOR_ARR = 200;
    constexpr SLONG TD3_INSTRUCTOR_ARR = 92;
} // namespace wp

struct SessionState {
    std::string mission_leaf;
    bool vanilla_campaign = false;
    bool cheated = false;
    bool won_evaluated = false;
    int cones_hit = 0;
    bool police1_witness_started = false;
    bool westcrime1_spoke_schwarz = false;
    bool gordout1_found_civ = false;

    // Transient per-mission Thing tracking (ThingIndex-keyed).
    std::unordered_set<uint16_t> peeing_things;
    std::unordered_set<uint16_t> disarmed_things;
    std::unordered_map<uint16_t, uint64_t> can_distracted_ms;

    // Can juggle streak per DIRT_dirt index.
    SLONG active_can_dirt = -1;
    int active_can_hits = 0;

    // Current continuous slide-tackle hit set.
    std::unordered_set<uint16_t> slide_swept_things;

    // Scoped lamppost shockwave context (not persisted).
    bool lamppost_ctx_active = false;
    Thing* lamppost_ctx_aggressor = nullptr;
};

IAchievementBackend* s_local_backend = nullptr;
IAchievementBackend* s_backend = nullptr;
SessionState s_session;
bool s_initialized = false;

// ---- Helpers ---------------------------------------------------------------

std::string extract_mission_leaf(const char* path)
{
    if (!path || !path[0])
        return "";
    const char* leaf = path;
    for (const char* p = path; *p; ++p) {
        if (*p == '/' || *p == '\\')
            leaf = p + 1;
    }
    std::string out(leaf);
    const size_t dot = out.rfind('.');
    if (dot != std::string::npos)
        out.resize(dot);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool is_mission(const char* name)
{
    return s_session.mission_leaf == name;
}

bool is_testdrive_mission(void)
{
    return is_mission("testdrive1a") || is_mission("testdrive2") || is_mission("testdrive3");
}

bool is_fight_exam_mission(void)
{
    return is_mission("fight1") || is_mission("fight2");
}

bool is_player_thing(const Thing* t)
{
    return t != nullptr && t == NET_PERSON(0);
}

bool is_mib_type(UBYTE person_type)
{
    return person_type == PERSON_MIB1 || person_type == PERSON_MIB2 || person_type == PERSON_MIB3;
}

bool is_hostile_enemy(const Thing* t)
{
    if (!t || t->Class != CLASS_PERSON || t == NET_PERSON(0))
        return false;
    const Person* p = t->Genus.Person;
    if (!p)
        return false;
    switch (p->PersonType) {
    case PERSON_THUG_RASTA:
    case PERSON_THUG_GREY:
    case PERSON_THUG_RED:
    case PERSON_MIB1:
    case PERSON_MIB2:
    case PERSON_MIB3:
        return true;
    default:
        return false;
    }
}

bool is_player_on_moving_vehicle_roof(const Thing* player)
{
    if (!player || player->Class != CLASS_PERSON)
        return false;
    if (player->OnFace <= 0 || player->OnFace >= next_prim_face4)
        return false;
    const PrimFace4* f4 = &prim_faces4[player->OnFace];
    if ((f4->FaceFlags & FACE_FLAG_WMOVE) == 0)
        return false;
    const SLONG wmove_index = f4->ThingIndex;
    if (wmove_index <= 0 || wmove_index >= WMOVE_face_upto)
        return false;
    const WMOVE_Face* wf = &WMOVE_face[wmove_index];
    if (!wf->thing)
        return false;
    const Thing* veh = TO_THING(wf->thing);
    if (!veh || veh->Class != CLASS_VEHICLE || !veh->Genus.Vehicle)
        return false;
    const SLONG speed = std::abs(veh->Genus.Vehicle->VelX) + std::abs(veh->Genus.Vehicle->VelZ);
    return speed >= CAR_SURF_MIN_SPEED || std::abs(veh->Velocity) >= CAR_SURF_MIN_SPEED;
}

bool is_eway_id_active(SLONG ew_id)
{
    if (!EWAY_way || EWAY_way_upto <= 1)
        return false;
    for (SLONG i = 1; i < EWAY_way_upto; ++i) {
        if (EWAY_way[i].id == ew_id) {
            return (EWAY_way[i].flag & EWAY_FLAG_ACTIVE) != 0;
        }
    }
    return false;
}

Thing* find_eway_person(SLONG ew_id)
{
    if (!EWAY_way || EWAY_way_upto <= 1)
        return nullptr;
    for (SLONG i = 1; i < EWAY_way_upto; ++i) {
        if (EWAY_way[i].id == ew_id) {
            const UWORD ti = EWAY_get_person(i);
            if (ti)
                return TO_THING(ti);
            return nullptr;
        }
    }
    return nullptr;
}

SLONG find_person_eway_id(const Thing* p_person)
{
    if (!p_person || !EWAY_way || EWAY_way_upto <= 1)
        return -1;
    const UWORD target_ti = THING_NUMBER(const_cast<Thing*>(p_person));
    for (SLONG i = 1; i < EWAY_way_upto; ++i) {
        if (EWAY_get_person(i) == target_ti)
            return EWAY_way[i].id;
    }
    return -1;
}

bool is_person_alive_and_free(Thing* p_person)
{
    if (!p_person || p_person->Class != CLASS_PERSON || !p_person->Genus.Person)
        return false;
    if (is_person_dead(p_person))
        return false;
    if (p_person->Genus.Person->Flags & FLAG_PERSON_ARRESTED)
        return false;
    return true;
}

bool can_evaluate(bool campaign_only)
{
    if (!g_feature_flags.ext_achievements || !s_backend)
        return false;
    if (s_session.cheated)
        return false;
    if (campaign_only && !s_session.vanilla_campaign)
        return false;
    return true;
}

void trigger_unlock(const char* api_name)
{
    const int idx = ACHIEVEMENTS_find_index(api_name);
    if (idx < 0)
        return;
    const AchievementDef& def = ACHIEVEMENTS_catalog()[idx];
    if (!can_evaluate(def.campaign_only))
        return;
    if (s_backend->unlock(api_name)) {
        ACHIEVEMENTS_enqueue_toast(idx);
    }
}

void trigger_bit(const char* api_name, uint32_t bit)
{
    const int idx = ACHIEVEMENTS_find_index(api_name);
    if (idx < 0)
        return;
    const AchievementDef& def = ACHIEVEMENTS_catalog()[idx];
    if (!can_evaluate(def.campaign_only))
        return;
    if (s_backend->set_bit(api_name, bit, def.progress_max)) {
        ACHIEVEMENTS_enqueue_toast(idx);
    }
}

std::filesystem::path utf8_fs_path(const std::string& s)
{
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

bool compute_file_fingerprint(const char* path, uint64_t* out_size, int64_t* out_mtime)
{
    if (!path || !path[0])
        return false;
    std::error_code ec;
    const std::filesystem::path p = utf8_fs_path(std::string(path));
    const auto sz = std::filesystem::file_size(p, ec);
    if (ec)
        return false;
    const auto wt = std::filesystem::last_write_time(p, ec);
    if (ec)
        return false;
    *out_size = static_cast<uint64_t>(sz);
    *out_mtime = static_cast<int64_t>(wt.time_since_epoch().count());
    return true;
}

std::string resolve_quicksave_disk_path(const char* quicksave_path)
{
    if (!quicksave_path || !quicksave_path[0])
        return "";
    char resolved[512] = {};
    USERDATA_resolve_write(quicksave_path, resolved, sizeof(resolved));
    return std::string(resolved);
}

std::string sidecar_path_for(const std::string& resolved_qs_path)
{
    return resolved_qs_path + ".ach.json";
}

} // namespace

// ---- Shared internal accessors ---------------------------------------------

IAchievementBackend* ACHIEVEMENTS_backend(void)
{
    return s_backend;
}

const char* ACHIEVEMENTS_current_mission_leaf(void)
{
    return s_session.mission_leaf.c_str();
}

bool ACHIEVEMENTS_current_is_vanilla_campaign(void)
{
    return s_session.vanilla_campaign;
}

// ---- Public lifecycle ------------------------------------------------------

void ACHIEVEMENTS_init(void)
{
    if (!g_feature_flags.ext_achievements || s_initialized)
        return;

    s_local_backend = ACHIEVEMENTS_create_local_backend();
    s_backend = ACHIEVEMENTS_create_steam_backend(s_local_backend);
    if (s_backend) {
        s_backend->init();
    }
    ACHIEVEMENTS_assets_init();
    s_initialized = true;
}

void ACHIEVEMENTS_shutdown(void)
{
    if (!s_initialized)
        return;
    if (s_backend) {
        s_backend->shutdown();
        if (s_backend != s_local_backend) {
            delete s_backend;
        }
        s_backend = nullptr;
    }
    if (s_local_backend) {
        delete s_local_backend;
        s_local_backend = nullptr;
    }
    ACHIEVEMENTS_assets_shutdown();
    s_initialized = false;
}

void ACHIEVEMENTS_tick(void)
{
    if (!g_feature_flags.ext_achievements || !s_backend)
        return;

    extern BOOL allow_debug_keys;
    extern BOOL dkeys_have_been_used;
    if (allow_debug_keys || dkeys_have_been_used) {
        s_session.cheated = true;
    }

    Thing* player = NET_PERSON(0);
    if (!player || player->SubState != SUB_STATE_RUNNING_SKID_STOP) {
        s_session.slide_swept_things.clear();
    }

    if ((GAME_STATE & GS_LEVEL_WON) && !s_session.won_evaluated) {
        ACHIEVEMENTS_on_mission_end(true);
    }

    s_backend->tick();
}

// ---- Mission / Quicksave / Cheat Lifecycle ---------------------------------

void ACHIEVEMENTS_on_mission_start(const char* level_path)
{
    if (!g_feature_flags.ext_achievements)
        return;

    s_session = SessionState{};
    s_session.mission_leaf = extract_mission_leaf(level_path);
    s_session.vanilla_campaign = !EXTRA_MISSIONS_is_active();
}

void ACHIEVEMENTS_on_mission_end(bool won)
{
    if (!g_feature_flags.ext_achievements || !s_backend)
        return;

    if (won && !s_session.won_evaluated && !s_session.cheated && s_session.vanilla_campaign) {
        s_session.won_evaluated = true;
        if (is_testdrive_mission() && s_session.cones_hit == 0) {
            trigger_unlock("miss_clean_driver");
        }
        if (is_fight_exam_mission() && stat_killed_thug == 0 && stat_arrested_thug > 0) {
            trigger_unlock("miss_by_the_book");
        }
        if (is_mission("westcrime1") && s_session.westcrime1_spoke_schwarz) {
            Thing* schwarz = find_eway_person(wp::WC1_SCHWARZ_NPC);
            if (is_person_alive_and_free(schwarz)) {
                trigger_unlock("miss_westcrime1_schwarz");
            }
        }
        if (is_mission("skymiss2") && EWAY_counter && EWAY_counter[1] == 0) {
            trigger_unlock("miss_skymiss2_no_losses");
        }
        if (is_mission("gordout1") && s_session.gordout1_found_civ) {
            Thing* civ = find_eway_person(wp::GORD_CIV_NPC);
            if (civ && !is_person_dead(civ)) {
                trigger_unlock("miss_gordout1_civilian");
            }
        }
    }

    s_backend->flush();
}

void ACHIEVEMENTS_mark_cheated(void)
{
    if (!g_feature_flags.ext_achievements)
        return;
    s_session.cheated = true;
}

bool ACHIEVEMENTS_is_cheated(void)
{
    return s_session.cheated;
}

void ACHIEVEMENTS_on_quicksave_save(const char* quicksave_path)
{
    if (!g_feature_flags.ext_achievements || !quicksave_path || !quicksave_path[0])
        return;

    const std::string disk_path = resolve_quicksave_disk_path(quicksave_path);
    uint64_t qsize = 0;
    int64_t qmtime = 0;
    if (!compute_file_fingerprint(disk_path.c_str(), &qsize, &qmtime))
        return;

    nlohmann::json j;
    j["schema_version"] = SIDECAR_SCHEMA_VERSION;
    j["qs_size"] = qsize;
    j["qs_mtime"] = qmtime;
    j["mission_leaf"] = s_session.mission_leaf;
    j["cheated"] = s_session.cheated;
    j["cones_hit"] = s_session.cones_hit;
    j["police1_witness_started"] = s_session.police1_witness_started;
    j["westcrime1_spoke_schwarz"] = s_session.westcrime1_spoke_schwarz;
    j["gordout1_found_civ"] = s_session.gordout1_found_civ;

    nlohmann::json peeing = nlohmann::json::array();
    for (uint16_t ti : s_session.peeing_things)
        peeing.push_back(ti);
    j["peeing_things"] = std::move(peeing);

    nlohmann::json disarmed = nlohmann::json::array();
    for (uint16_t ti : s_session.disarmed_things)
        disarmed.push_back(ti);
    j["disarmed_things"] = std::move(disarmed);

    try {
        const std::string sp = sidecar_path_for(disk_path);
        std::ofstream out(utf8_fs_path(sp), std::ios::binary | std::ios::trunc);
        if (out) {
            const std::string dump = j.dump(2);
            out.write(dump.data(), static_cast<std::streamsize>(dump.size()));
        }
    } catch (...) {
    }
}

void ACHIEVEMENTS_on_quicksave_load(const char* quicksave_path)
{
    if (!g_feature_flags.ext_achievements || !quicksave_path || !quicksave_path[0])
        return;

    const std::string disk_path = resolve_quicksave_disk_path(quicksave_path);
    uint64_t qsize = 0;
    int64_t qmtime = 0;
    if (!compute_file_fingerprint(disk_path.c_str(), &qsize, &qmtime)) {
        s_session.cheated = true;
        return;
    }

    const std::string sp = sidecar_path_for(disk_path);
    std::ifstream in(utf8_fs_path(sp), std::ios::binary);
    if (!in) {
        // Missing sidecar (e.g. legacy save or deleted sidecar): treat as tainted.
        s_session.cheated = true;
        return;
    }

    const nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        s_session.cheated = true;
        return;
    }

    const uint64_t saved_size = j.value("qs_size", uint64_t(0));
    const int64_t saved_mtime = j.value("qs_mtime", int64_t(0));
    if (saved_size != qsize || saved_mtime != qmtime) {
        s_session.cheated = true;
        return;
    }

    s_session.cheated = j.value("cheated", false);
    s_session.cones_hit = j.value("cones_hit", 0);
    s_session.police1_witness_started = j.value("police1_witness_started", false);
    s_session.westcrime1_spoke_schwarz = j.value("westcrime1_spoke_schwarz", false);
    s_session.gordout1_found_civ = j.value("gordout1_found_civ", false);

    s_session.peeing_things.clear();
    if (j.contains("peeing_things") && j["peeing_things"].is_array()) {
        for (const auto& v : j["peeing_things"]) {
            if (v.is_number_unsigned())
                s_session.peeing_things.insert(v.get<uint16_t>());
        }
    }
    s_session.disarmed_things.clear();
    if (j.contains("disarmed_things") && j["disarmed_things"].is_array()) {
        for (const auto& v : j["disarmed_things"]) {
            if (v.is_number_unsigned())
                s_session.disarmed_things.insert(v.get<uint16_t>());
        }
    }
}

// ---- Gameplay & Mission Hooks ----------------------------------------------

void ACHIEVEMENTS_on_waypoint_active(SLONG ew_id)
{
    if (!can_evaluate(/*campaign_only=*/true))
        return;

    if (is_mission("police1")) {
        if (ew_id == wp::P1_MUGGER_1_ARR)
            trigger_bit("miss_police1_all_muggers", 0);
        else if (ew_id == wp::P1_MUGGER_2_ARR)
            trigger_bit("miss_police1_all_muggers", 1);
        else if (ew_id == wp::P1_MUGGER_3_ARR)
            trigger_bit("miss_police1_all_muggers", 2);
        else if (ew_id == wp::P1_WITNESS_START)
            s_session.police1_witness_started = true;
        else if (ew_id == wp::P1_WITNESS_FINALE && s_session.police1_witness_started)
            trigger_unlock("miss_police1_witnesses");
        else if (ew_id == wp::P1_PEE_ARRESTED)
            trigger_unlock("miss_caught_short");
        return;
    }

    if (is_mission("police2")) {
        if (ew_id == wp::P2_ALIEN_TALK) {
            trigger_bit("miss_alien_contacts", 0);
        } else if (ew_id == wp::P2_MILES_REWARD) {
            trigger_unlock("miss_police2_miles");
        } else if (ew_id == wp::P2_MUCKY_RIGHT) {
            if (is_eway_id_active(wp::P2_MUCKY_REVEAL)
                && !is_eway_id_active(wp::P2_MUCKY_WRONG_1)
                && !is_eway_id_active(wp::P2_MUCKY_WRONG_2)) {
                trigger_unlock("miss_police2_mucky");
            }
        }
        return;
    }

    if (is_mission("police3")) {
        if (ew_id == wp::P3_DEEKS_ARRESTED)
            trigger_unlock("joke_deeks");
        return;
    }

    if (is_mission("bball2")) {
        if (ew_id == wp::BB2_STASH)
            trigger_unlock("miss_bball2_stash");
        else if (ew_id == wp::BB2_CORPSE)
            trigger_unlock("miss_bball2_corpse");
        return;
    }

    if (is_mission("wstores1")) {
        if (ew_id == wp::WS1_MARY_ARRESTED)
            trigger_unlock("miss_wstores1_mary");
        else if (ew_id == wp::WS1_ALIEN_TALK)
            trigger_bit("miss_alien_contacts", 1);
        return;
    }

    if (is_mission("e3")) {
        if (ew_id == wp::E3_LIFE_SAVED) {
            Thing* jumper = find_eway_person(wp::E3_JUMPER_NPC);
            if (jumper && !is_person_dead(jumper))
                trigger_unlock("miss_e3_jumper");
        }
        return;
    }

    if (is_mission("westcrime1")) {
        if (ew_id == wp::WC1_SCHWARZ_TALK)
            s_session.westcrime1_spoke_schwarz = true;
        return;
    }

    if (is_mission("carbomb1")) {
        if (ew_id == wp::CB1_TAPE_CONV || ew_id == wp::CB1_TAPE_WIN)
            trigger_unlock("miss_carbomb1_tape");
        else if (ew_id == wp::CB1_ALIEN_TALK)
            trigger_bit("miss_alien_contacts", 2);
        return;
    }

    if (is_mission("botanicc")) {
        for (uint32_t bit = 0; bit < 6u; ++bit) {
            if (ew_id == wp::BOT_PLAQUES[bit]) {
                trigger_bit("miss_botanicc_tourist", bit);
                return;
            }
        }
        if (ew_id == wp::BOT_GORDANSKY_ARR)
            trigger_unlock("joke_gordansky");
        return;
    }

    if (is_mission("semtex")) {
        if (ew_id == wp::SMTX_THANK_CONV) {
            trigger_unlock("miss_semtex_rooftop");
        } else if (ew_id == wp::SMTX_THUG_KILLED && !is_eway_id_active(wp::SMTX_VICTIM_DEAD)) {
            Thing* victim = find_eway_person(wp::SMTX_VICTIM_NPC);
            if (victim && !is_person_dead(victim))
                trigger_unlock("miss_semtex_rooftop");
        }
        return;
    }

    if (is_mission("awol1")) {
        if (ew_id == wp::AWOL_KNOCK_RUN)
            trigger_unlock("miss_awol1_knock");
        return;
    }

    if (is_mission("park2")) {
        if (ew_id == wp::PARK2_MURDER_SQUAD)
            trigger_bit("miss_park2_bonus_squads", 0);
        else if (ew_id == wp::PARK2_FALCON_GROUP)
            trigger_bit("miss_park2_bonus_squads", 1);
        return;
    }

    if (is_mission("gordout1")) {
        if (ew_id == wp::GORD_CIV_CONV)
            s_session.gordout1_found_civ = true;
        else if (ew_id == wp::GORD_GORDANSKY_ARR)
            trigger_unlock("joke_gordansky");
        return;
    }

    if (is_mission("gangorder2")) {
        if (ew_id == wp::GANG2_ALT_WIN && is_eway_id_active(wp::GANG2_TARGET_DEAD))
            trigger_unlock("miss_gangorder2_plan_b");
        return;
    }

    if (is_mission("testdrive1a") && ew_id == wp::TD1A_INSTRUCTOR_ARR) {
        trigger_unlock("joke_friendly_cuff");
    } else if (is_mission("testdrive2") && ew_id == wp::TD2_INSTRUCTOR_ARR) {
        trigger_unlock("joke_friendly_cuff");
    } else if (is_mission("testdrive3") && ew_id == wp::TD3_INSTRUCTOR_ARR) {
        trigger_unlock("joke_friendly_cuff");
    }
}

void ACHIEVEMENTS_on_treasure_pickup(SLONG ew_id)
{
    if (!can_evaluate(/*campaign_only=*/true))
        return;
    if (is_mission("baalrog3") && ew_id == wp::BAAL_TREASURE_BADGE) {
        trigger_unlock("miss_baalrog3_badge");
    }
}

void ACHIEVEMENTS_on_person_arrested(Thing* p_arrester, Thing* p_victim)
{
    if (!g_feature_flags.ext_achievements || !s_backend || s_session.cheated)
        return;
    if (!is_player_thing(p_arrester) || !p_victim || p_victim->Class != CLASS_PERSON)
        return;

    const uint16_t ti = THING_NUMBER(p_victim);

    // Mechanic: Disarmed & Booked
    if (s_session.disarmed_things.count(ti) != 0) {
        trigger_unlock("mech_disarm_arrest");
    }

    // Campaign mission arrest checks
    if (!s_session.vanilla_campaign)
        return;

    if (s_session.peeing_things.count(ti) != 0
        && (is_mission("police1") || is_mission("wstores1"))) {
        trigger_unlock("miss_caught_short");
    }

    const SLONG victim_ew_id = find_person_eway_id(p_victim);
    if (victim_ew_id <= 0)
        return;

    if (is_mission("police3") && victim_ew_id == wp::P3_PIGEON_RUNNER) {
        trigger_unlock("miss_police3_pigeons");
    } else if (is_mission("awol1") && victim_ew_id == wp::AWOL_CHALLENGE_PUNK) {
        trigger_unlock("miss_awol1_challenge");
    } else if (is_mission("semtex") && victim_ew_id == wp::SMTX_DEEKS_NPC) {
        trigger_unlock("joke_deeks");
    } else if (is_mission("semtex") && victim_ew_id == wp::SMTX_THUG_NPC) {
        Thing* civ = find_eway_person(wp::SMTX_VICTIM_NPC);
        if (civ && !is_person_dead(civ))
            trigger_unlock("miss_semtex_rooftop");
    }
}

void ACHIEVEMENTS_on_person_neutralized(Thing* p_attacker, Thing* p_victim, bool killed, bool stealth_whip)
{
    (void)killed;
    if (!g_feature_flags.ext_achievements || !s_backend || s_session.cheated)
        return;
    if (!is_player_thing(p_attacker) || !p_victim)
        return;

    if (is_hostile_enemy(p_victim)) {
        if (is_player_on_moving_vehicle_roof(p_attacker)) {
            trigger_unlock("mech_car_surf");
        }
        if (stealth_whip) {
            const uint16_t ti = THING_NUMBER(p_victim);
            auto it = s_session.can_distracted_ms.find(ti);
            if (it != s_session.can_distracted_ms.end()) {
                const uint64_t now = sdl3_get_ticks();
                if (now >= it->second && (now - it->second) <= CAN_STEALTH_WINDOW_MS) {
                    trigger_unlock("mech_can_stealth_ko");
                }
            }
        }
    }
}

void ACHIEVEMENTS_on_can_event(SLONG dirt_index, Thing* p_shooter, bool hit_by_gun)
{
    if (!can_evaluate(/*campaign_only=*/false))
        return;

    if (!hit_by_gun) {
        if (dirt_index == s_session.active_can_dirt) {
            s_session.active_can_dirt = -1;
            s_session.active_can_hits = 0;
        }
        return;
    }

    if (!is_player_thing(p_shooter))
        return;

    if (s_session.active_can_dirt != dirt_index) {
        s_session.active_can_dirt = dirt_index;
        s_session.active_can_hits = 1;
    } else {
        s_session.active_can_hits += 1;
    }

    if (s_session.active_can_hits >= CAN_JUGGLE_TARGET_HITS) {
        trigger_unlock("mech_can_juggle");
    }
}

void ACHIEVEMENTS_on_can_distract(Thing* p_enemy)
{
    if (!can_evaluate(/*campaign_only=*/false) || !is_hostile_enemy(p_enemy))
        return;
    s_session.can_distracted_ms[THING_NUMBER(p_enemy)] = sdl3_get_ticks();
}

void ACHIEVEMENTS_on_drop_on_head(Thing* p_attacker, Thing* p_victim, SLONG dy)
{
    if (!can_evaluate(/*campaign_only=*/false))
        return;
    if (is_player_thing(p_attacker) && is_hostile_enemy(p_victim) && dy <= GOOMBA_STOMP_MIN_DOWN_DY) {
        trigger_unlock("mech_goomba_stomp");
    }
}

void ACHIEVEMENTS_on_leg_sweep(Thing* p_attacker, Thing* p_victim, bool from_block_counter, bool from_slide)
{
    if (!can_evaluate(/*campaign_only=*/false))
        return;
    if (!is_player_thing(p_attacker) || !is_hostile_enemy(p_victim))
        return;

    if (from_block_counter) {
        trigger_unlock("mech_block_sweep");
    }
    if (from_slide) {
        s_session.slide_swept_things.insert(THING_NUMBER(p_victim));
        if (static_cast<int>(s_session.slide_swept_things.size()) >= SLIDE_BOWLING_MIN_ENEMIES) {
            trigger_unlock("mech_slide_bowling");
        }
    }
}

void ACHIEVEMENTS_on_slide_end(void)
{
    s_session.slide_swept_things.clear();
}

void ACHIEVEMENTS_on_melee_disarm(Thing* p_attacker, Thing* p_victim)
{
    if (!can_evaluate(/*campaign_only=*/false))
        return;
    if (is_player_thing(p_attacker) && is_hostile_enemy(p_victim)) {
        s_session.disarmed_things.insert(THING_NUMBER(p_victim));
    }
}

void ACHIEVEMENTS_on_hard_landing(Thing* p_person, SLONG dy, bool survived)
{
    if (!can_evaluate(/*campaign_only=*/false) || !survived)
        return;
    if (!is_player_thing(p_person) || !p_person->Genus.Person)
        return;
    if (p_person->Genus.Person->PersonType == PERSON_ROPER && dy <= IRON_ROPER_MAX_FALL_DY) {
        trigger_unlock("mech_iron_roper");
    }
}

void ACHIEVEMENTS_set_lamppost_context(bool active, Thing* p_aggressor)
{
    s_session.lamppost_ctx_active = active;
    s_session.lamppost_ctx_aggressor = active ? p_aggressor : nullptr;
}

void ACHIEVEMENTS_on_shockwave_hit(Thing* p_aggressor, Thing* p_victim, SLONG hitpoints)
{
    if (!can_evaluate(/*campaign_only=*/false) || hitpoints <= 0 || !is_hostile_enemy(p_victim))
        return;

    if (s_session.lamppost_ctx_active) {
        // Player on foot or player's car (which passes nullptr aggressor) knocked down the lamppost.
        if (s_session.lamppost_ctx_aggressor == nullptr
            || is_player_thing(s_session.lamppost_ctx_aggressor)
            || s_session.lamppost_ctx_aggressor->Class == CLASS_VEHICLE) {
            trigger_unlock("mech_lamppost_kill");
        }
    }

    if (p_aggressor && p_aggressor != p_victim
        && p_aggressor->Class == CLASS_PERSON && p_aggressor->Genus.Person
        && is_mib_type(p_aggressor->Genus.Person->PersonType)) {
        trigger_unlock("mech_mib_collateral");
    }
}

void ACHIEVEMENTS_on_hazard_jumped(void)
{
    if (!can_evaluate(/*campaign_only=*/false))
        return;
    trigger_unlock("mech_jump_hazard");
}

void ACHIEVEMENTS_on_person_peed(Thing* p_person)
{
    if (!g_feature_flags.ext_achievements || !p_person || p_person->Class != CLASS_PERSON)
        return;
    s_session.peeing_things.insert(THING_NUMBER(p_person));
}

void ACHIEVEMENTS_on_cone_hit(void)
{
    if (!g_feature_flags.ext_achievements)
        return;
    s_session.cones_hit += 1;
}

void ACHIEVEMENTS_on_grenade_hand_explosion(Thing* p_person)
{
    if (!can_evaluate(/*campaign_only=*/false))
        return;
    if (is_player_thing(p_person)) {
        trigger_unlock("joke_hot_potato");
    }
}

void ACHIEVEMENTS_on_bench_sit(Thing* p_person)
{
    if (!can_evaluate(/*campaign_only=*/false))
        return;
    if (is_player_thing(p_person)) {
        trigger_unlock("mech_bench_sit");
    }
}

void ACHIEVEMENTS_on_flying_kick_hit(Thing* p_attacker, Thing* p_victim)
{
    if (!can_evaluate(/*campaign_only=*/false))
        return;
    if (is_player_thing(p_attacker) && is_hostile_enemy(p_victim)) {
        trigger_unlock("mech_flying_kick");
    }
}
