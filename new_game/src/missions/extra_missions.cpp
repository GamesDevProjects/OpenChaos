// Extra Missions & Custom Campaign Pack core: pack discovery, pack.json parser,
// parent-based progression, per-pack save persistence, vanilla RAM isolation,
// asset overlay resolver, and mission launch/return lifecycle.

#define EXTRA_MISSIONS_INTERNAL
#include "missions/extra_missions.h"
#include "missions/extra_missions_ucm.h"

#include "feature_flags.h"
#include "engine/audio/music_globals.h" // MUSIC_bodge_code
#include "engine/io/file.h" // FILE_resolve_ci
#include "engine/io/user_data.h" // USERDATA_root, USERDATA_resolve_write
#include "game/game_types.h" // the_game, VIOLENCE
#include "game/input_actions_globals.h" // g_bPunishMePleaseICheatedOnThisLevel
#include "localization/localization.h" // LOC_active_mod, LOC_font2d_mapped, LOC_own_menu
#include "map/supermap_globals.h" // DONT_load
#include "things/core/thing.h" // NET_PLAYER, NET_PERSON, PERSON_ROPER
#include "ui/frontend/frontend.h" // FE_MAINMENU, FE_EXTRA_PACKS, FE_EXTRA_MISSIONS, FE_EXTRA_BRIEF, FRONTEND_mode
#include "ui/frontend/frontend_globals.h" // menu_state, this_level_has_the_balrog, this_level_has_bane, is_semtex
#include "ui/frontend/startscr_globals.h" // STARTSCR_mission

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;

namespace {

constexpr const char* EXTRA_LOG_PREFIX = "extra_missions: ";
constexpr const char* EXTRA_MISSIONS_DIR = "mission";
constexpr const char* EXTRA_MANIFEST_FILE = "pack.json";
constexpr const char* EXTRA_SAVES_PREFIX = "saves/missions/";
constexpr size_t EXTRA_MANIFEST_MAX_BYTES = 512u * 1024u;
constexpr size_t EXTRA_SAVE_MAX_BYTES = 256u * 1024u;
constexpr size_t EXTRA_NAME_MAX_BYTES = 64;
constexpr int EXTRA_SCHEMA_VERSION = 1;

struct VanillaStatsSnapshot {
    bool valid = false;
    UBYTE darci_strength = 0;
    UBYTE darci_constitution = 0;
    UBYTE darci_skill = 0;
    UBYTE darci_stamina = 0;
    UBYTE roper_strength = 0;
    UBYTE roper_constitution = 0;
    UBYTE roper_skill = 0;
    UBYTE roper_stamina = 0;
    UBYTE darci_dead_civ_warnings = 0;
};

struct ActiveExtraSession {
    bool active = false;
    std::string pack_id;
    std::string pack_dir_utf8;
    std::string mission_id;
    VanillaStatsSnapshot vanilla_snapshot;
};

static std::vector<ExtraMissionPack> s_packs;
static bool s_discovered = false;
static int s_selected_pack = 0;
static int s_selected_mission = 0;
static std::string s_preview_pack_dir;
static ActiveExtraSession s_session;
static bool s_return_to_missions = false;
static std::string s_return_pack_id;
static std::string s_return_mission_id;
static bool s_cli_pending = false;
static std::string s_cli_pack_id;
static std::string s_cli_mission_id;

// ---------------------------------------------------------------------------
// Path & string helpers
// ---------------------------------------------------------------------------

static fs::path path_from_utf8(const std::string& s)
{
    return fs::path(std::u8string((const char8_t*)s.data(), s.size()));
}

static std::string path_to_utf8(const fs::path& p)
{
    const std::u8string u = p.generic_u8string();
    return std::string((const char*)u.data(), u.size());
}

static bool ascii_iequal(const std::string& a, const std::string& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb - 'A' + 'a');
        if (ca != cb)
            return false;
    }
    return true;
}

static int ascii_icmp(const std::string& a, const std::string& b)
{
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z')
            ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb)
            return (ca < cb) ? -1 : 1;
    }
    if (a.size() != b.size())
        return (a.size() < b.size()) ? -1 : 1;
    return 0;
}

static bool check_pack_id(const std::string& name, const char** reason)
{
    if (name.empty()) {
        *reason = "empty name";
        return false;
    }
    if (name.size() > EXTRA_NAME_MAX_BYTES) {
        *reason = "name too long";
        return false;
    }
    if (name == "." || name.find("..") != std::string::npos) {
        *reason = "name contains '..'";
        return false;
    }
    for (char c : name) {
        if (c == '/' || c == '\\' || c == ':') {
            *reason = "name contains path separator or colon";
            return false;
        }
        if ((unsigned char)c < 0x20) {
            *reason = "name contains control character";
            return false;
        }
    }
    return true;
}

static bool read_text_file(const fs::path& file, size_t max_bytes, std::string& out)
{
    out.clear();
    std::error_code ec;
    const uintmax_t sz = fs::file_size(file, ec);
    if (ec || sz > max_bytes)
        return false;

    std::ifstream in(file, std::ios::binary);
    if (!in)
        return false;

    out.resize((size_t)sz);
    if (sz > 0) {
        in.read(out.data(), (std::streamsize)sz);
        if (!in)
            return false;
    }
    // Strip optional UTF-8 BOM.
    if (out.size() >= 3
        && (unsigned char)out[0] == 0xEF
        && (unsigned char)out[1] == 0xBB
        && (unsigned char)out[2] == 0xBF) {
        out.erase(0, 3);
    }
    return true;
}

static std::string file_stem(const std::string& rel_path)
{
    size_t slash = rel_path.find_last_of("/\\");
    std::string leaf = (slash == std::string::npos) ? rel_path : rel_path.substr(slash + 1);
    size_t dot = leaf.find_last_of('.');
    if (dot != std::string::npos)
        leaf.resize(dot);
    return leaf;
}

static UBYTE clamp_stat(int64_t v)
{
    if (v < 0)
        return 0;
    if (v > 255)
        return 255;
    return (UBYTE)v;
}

static bool parse_json_stat(const nlohmann::json& val, UBYTE& dst)
{
    if (val.is_number_unsigned()) {
        const uint64_t u = val.get<uint64_t>();
        dst = (u > 255u) ? (UBYTE)255 : (UBYTE)u;
        return true;
    }
    if (val.is_number_integer()) {
        dst = clamp_stat(val.get<int64_t>());
        return true;
    }
    return false;
}

// Decodes one UTF-8 code point starting at s[i]; advances i. Returns 0xFFFD on error.
static uint32_t decode_utf8(const std::string& s, size_t& i)
{
    const unsigned char c0 = (unsigned char)s[i++];
    if (c0 < 0x80)
        return c0;
    if ((c0 & 0xE0) == 0xC0 && i < s.size()) {
        const unsigned char c1 = (unsigned char)s[i];
        if ((c1 & 0xC0) == 0x80) {
            i++;
            const uint32_t cp = ((uint32_t)(c0 & 0x1F) << 6) | (uint32_t)(c1 & 0x3F);
            return (cp >= 0x80) ? cp : 0xFFFD;
        }
    } else if ((c0 & 0xF0) == 0xE0 && i + 1 < s.size()) {
        const unsigned char c1 = (unsigned char)s[i];
        const unsigned char c2 = (unsigned char)s[i + 1];
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80) {
            i += 2;
            const uint32_t cp = ((uint32_t)(c0 & 0x0F) << 12)
                | ((uint32_t)(c1 & 0x3F) << 6)
                | (uint32_t)(c2 & 0x3F);
            return (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) ? cp : 0xFFFD;
        }
    } else if ((c0 & 0xF8) == 0xF0 && i + 2 < s.size()) {
        const unsigned char c1 = (unsigned char)s[i];
        const unsigned char c2 = (unsigned char)s[i + 1];
        const unsigned char c3 = (unsigned char)s[i + 2];
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80 && (c3 & 0xC0) == 0x80) {
            i += 3;
            const uint32_t cp = ((uint32_t)(c0 & 0x07) << 18)
                | ((uint32_t)(c1 & 0x3F) << 12)
                | ((uint32_t)(c2 & 0x3F) << 6)
                | (uint32_t)(c3 & 0x3F);
            return (cp >= 0x10000 && cp <= 0x10FFFF) ? cp : 0xFFFD;
        }
    }
    return 0xFFFD;
}

static int unicode_to_cp1251(uint32_t cp)
{
    if (cp >= 0x0410 && cp <= 0x044F)
        return (int)(0xC0 + (cp - 0x0410));
    switch (cp) {
    case 0x0401:
        return 0xA8; // Ё
    case 0x0451:
        return 0xB8; // ё
    case 0x0404:
        return 0xAA;
    case 0x0454:
        return 0xBA;
    case 0x0406:
        return 0xB2;
    case 0x0456:
        return 0xB3;
    case 0x0407:
        return 0xAF;
    case 0x0457:
        return 0xBF;
    case 0x0490:
        return 0xA5;
    case 0x0491:
        return 0xB4;
    case 0x2116:
        return 0xB9; // №
    default:
        return -1;
    }
}

// ---------------------------------------------------------------------------
// Per-pack save file (saves/missions/<pack_id>.json)
// ---------------------------------------------------------------------------

static std::string pack_save_rel_path(const std::string& pack_id)
{
    return std::string(EXTRA_SAVES_PREFIX) + pack_id + ".json";
}

static void init_pack_save_defaults(ExtraMissionPack& pack)
{
    pack.save.completed.clear();
    pack.save.best_found.clear();
    pack.save.darci = pack.starting_stats;
    pack.save.roper = pack.starting_stats;
}

static void parse_stats_obj(const nlohmann::json& obj, ExtraMissionStats& out)
{
    if (!obj.is_object())
        return;
    auto read_one = [&](const char* key, UBYTE& dst) {
        auto it = obj.find(key);
        if (it != obj.end())
            parse_json_stat(*it, dst);
    };
    read_one("strength", out.strength);
    read_one("constitution", out.constitution);
    read_one("skill", out.skill);
    read_one("stamina", out.stamina);
}

static void load_pack_save(ExtraMissionPack& pack)
{
    init_pack_save_defaults(pack);
    if (!pack.save_progress)
        return;

    const std::string rel = pack_save_rel_path(pack.pack_id);
    std::string text;
    bool loaded = false;

    const char* user_root = USERDATA_root();
    if (user_root && user_root[0]) {
        const fs::path up = path_from_utf8(std::string(user_root) + rel);
        loaded = read_text_file(up, EXTRA_SAVE_MAX_BYTES, text);
    }
    if (!loaded) {
        const fs::path cp = path_from_utf8(rel);
        loaded = read_text_file(cp, EXTRA_SAVE_MAX_BYTES, text);
    }
    if (!loaded)
        return;

    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        fprintf(stderr, "%ssave for '%s' is not valid JSON, ignoring\n", EXTRA_LOG_PREFIX, pack.pack_id.c_str());
        return;
    }

    auto sv = j.find("schema_version");
    if (sv != j.end() && sv->is_number_integer() && sv->get<int>() > EXTRA_SCHEMA_VERSION) {
        fprintf(stderr, "%ssave for '%s' has unsupported schema_version %d, ignoring\n",
            EXTRA_LOG_PREFIX, pack.pack_id.c_str(), sv->get<int>());
        return;
    }

    auto comp = j.find("completed");
    if (comp != j.end() && comp->is_array()) {
        for (const auto& item : *comp) {
            if (item.is_string()) {
                const std::string id = item.get<std::string>();
                if (!id.empty())
                    pack.save.completed.insert(id);
            } else if (item.is_number_integer()) {
                pack.save.completed.insert(std::to_string(item.get<int64_t>()));
            }
        }
    }

    auto stats = j.find("stats");
    if (stats != j.end() && stats->is_object()) {
        auto d = stats->find("darci");
        if (d != stats->end())
            parse_stats_obj(*d, pack.save.darci);
        auto r = stats->find("roper");
        if (r != stats->end())
            parse_stats_obj(*r, pack.save.roper);
    }

    auto bf = j.find("best_found");
    if (bf != j.end() && bf->is_object()) {
        for (auto it = bf->begin(); it != bf->end(); ++it) {
            if (!it.value().is_array() || it.value().size() < 4)
                continue;
            std::array<UBYTE, 4> arr = { 0, 0, 0, 0 };
            for (size_t k = 0; k < 4; k++) {
                parse_json_stat(it.value()[k], arr[k]);
            }
            pack.save.best_found[it.key()] = arr;
        }
    }
}

static bool write_pack_save(const ExtraMissionPack& pack)
{
    if (!pack.save_progress)
        return true;

    const std::string rel = pack_save_rel_path(pack.pack_id);
    char wpath[512];
    USERDATA_resolve_write(rel.c_str(), wpath, sizeof(wpath));

    const fs::path target = path_from_utf8(wpath);
    std::error_code ec;
    if (target.has_parent_path())
        fs::create_directories(target.parent_path(), ec);

    std::vector<std::string> completed_sorted(pack.save.completed.begin(), pack.save.completed.end());
    std::sort(completed_sorted.begin(), completed_sorted.end());

    nlohmann::json bf_json = nlohmann::json::object();
    for (const auto& kv : pack.save.best_found) {
        bf_json[kv.first] = {
            (int)kv.second[0],
            (int)kv.second[1],
            (int)kv.second[2],
            (int)kv.second[3],
        };
    }

    nlohmann::json root;
    root["schema_version"] = EXTRA_SCHEMA_VERSION;
    root["pack_id"] = pack.pack_id;
    root["completed"] = completed_sorted;
    root["stats"] = {
        { "darci", {
              { "strength", (int)pack.save.darci.strength },
              { "constitution", (int)pack.save.darci.constitution },
              { "skill", (int)pack.save.darci.skill },
              { "stamina", (int)pack.save.darci.stamina },
          } },
        { "roper", {
              { "strength", (int)pack.save.roper.strength },
              { "constitution", (int)pack.save.roper.constitution },
              { "skill", (int)pack.save.roper.skill },
              { "stamina", (int)pack.save.roper.stamina },
          } },
    };
    root["best_found"] = bf_json;

    const fs::path tmp = path_from_utf8(std::string(wpath) + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            fprintf(stderr, "%scannot write temp save file '%s.tmp'\n", EXTRA_LOG_PREFIX, wpath);
            return false;
        }
        const std::string serialized = root.dump(2) + "\n";
        out.write(serialized.data(), (std::streamsize)serialized.size());
        out.flush();
        if (!out) {
            fprintf(stderr, "%sfailed writing temp save file '%s.tmp'\n", EXTRA_LOG_PREFIX, wpath);
            out.close();
            fs::remove(tmp, ec);
            return false;
        }
    }

    ec.clear();
    fs::rename(tmp, target, ec);
    if (ec) {
        std::error_code rm_ec;
        fs::remove(target, rm_ec);
        ec.clear();
        fs::rename(tmp, target, ec);
    }
    if (ec) {
        fprintf(stderr, "%sfailed renaming save file into '%s': %s\n",
            EXTRA_LOG_PREFIX, wpath, ec.message().c_str());
        std::error_code rm_ec;
        fs::remove(tmp, rm_ec);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// pack.json + optional pack.<mod>.json parser
// ---------------------------------------------------------------------------

static bool parse_id_value(const nlohmann::json& val, std::string& out)
{
    if (val.is_string()) {
        out = val.get<std::string>();
        return !out.empty();
    }
    if (val.is_number_integer()) {
        out = std::to_string(val.get<int64_t>());
        return true;
    }
    return false;
}

static bool is_root_parent_token(const nlohmann::json& val)
{
    if (val.is_null())
        return true;
    if (val.is_number_integer() && val.get<int64_t>() == -1)
        return true;
    if (val.is_string()) {
        const std::string s = val.get<std::string>();
        return s.empty() || s == "-1";
    }
    return false;
}

static UBYTE parse_music_mode(const std::string& mode)
{
    if (ascii_iequal(mode, "fight"))
        return 1;
    if (ascii_iequal(mode, "assault"))
        return 2;
    if (ascii_iequal(mode, "drive"))
        return 3;
    if (ascii_iequal(mode, "finale"))
        return 4;
    return 0;
}

static void validate_parent_graph(const ExtraMissionPack& pack)
{
    std::unordered_map<std::string, size_t> id_to_idx;
    for (size_t i = 0; i < pack.missions.size(); i++)
        id_to_idx[pack.missions[i].id] = i;

    for (const ExtraMissionEntry& m : pack.missions) {
        for (const std::string& p : m.parents) {
            if (id_to_idx.find(p) == id_to_idx.end()) {
                fprintf(stderr, "%spack '%s': mission '%s' references unknown parent '%s'\n",
                    EXTRA_LOG_PREFIX, pack.pack_id.c_str(), m.id.c_str(), p.c_str());
            }
        }
    }

    // 3-color DFS cycle detection (0=unvisited, 1=visiting, 2=done).
    std::vector<uint8_t> color(pack.missions.size(), 0);
    bool cycle_logged = false;
    auto dfs = [&](auto&& self, size_t u) -> void {
        color[u] = 1;
        for (const std::string& p : pack.missions[u].parents) {
            auto it = id_to_idx.find(p);
            if (it == id_to_idx.end())
                continue;
            const size_t v = it->second;
            if (color[v] == 1) {
                if (!cycle_logged) {
                    fprintf(stderr, "%spack '%s': parent cycle detected involving mission '%s'\n",
                        EXTRA_LOG_PREFIX, pack.pack_id.c_str(), pack.missions[u].id.c_str());
                    cycle_logged = true;
                }
            } else if (color[v] == 0) {
                self(self, v);
            }
        }
        color[u] = 2;
    };
    for (size_t i = 0; i < pack.missions.size(); i++) {
        if (color[i] == 0)
            dfs(dfs, i);
    }
}

static void apply_pack_localization_override(const fs::path& dir, ExtraMissionPack& pack)
{
    const char* active_mod = LOC_active_mod();
    if (!active_mod || !active_mod[0])
        return;

    const std::string loc_file = std::string("pack.") + active_mod + ".json";
    const fs::path p = dir / path_from_utf8(loc_file);
    std::error_code ec;
    if (!fs::is_regular_file(p, ec))
        return;

    std::string text;
    if (!read_text_file(p, EXTRA_MANIFEST_MAX_BYTES, text))
        return;

    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        fprintf(stderr, "%spack '%s': invalid localization override '%s'\n",
            EXTRA_LOG_PREFIX, pack.pack_id.c_str(), loc_file.c_str());
        return;
    }

    auto override_str = [](const nlohmann::json& obj, const char* key, std::string& dst, bool raw_path = false) {
        auto it = obj.find(key);
        if (it == obj.end() || !it->is_string())
            return;
        const std::string val = it->get<std::string>();
        if (raw_path) {
            if (val.empty()) {
                dst.clear();
            } else {
                char norm[512];
                if (EXTRA_MISSIONS_normalize_rel_path(val.c_str(), norm, sizeof(norm)))
                    dst = norm;
            }
        } else {
            dst = EXTRA_MISSIONS_utf8_to_display(val);
        }
    };

    override_str(j, "title", pack.title);
    override_str(j, "author", pack.author);
    override_str(j, "description", pack.description);

    auto mit = j.find("missions");
    if (mit == j.end())
        return;

    std::unordered_map<std::string, ExtraMissionEntry*> by_id;
    for (ExtraMissionEntry& m : pack.missions)
        by_id[m.id] = &m;

    auto apply_one = [&](const std::string& id, const nlohmann::json& mobj) {
        if (!mobj.is_object())
            return;
        auto found = by_id.find(id);
        if (found == by_id.end())
            return;
        ExtraMissionEntry& dst = *found->second;
        override_str(mobj, "title", dst.title);
        override_str(mobj, "category", dst.category);
        override_str(mobj, "briefing", dst.briefing);
        override_str(mobj, "briefing_voice", dst.briefing_voice, true);
        override_str(mobj, "notes", dst.notes);
    };

    if (mit->is_object()) {
        for (auto it = mit->begin(); it != mit->end(); ++it)
            apply_one(it.key(), it.value());
    } else if (mit->is_array()) {
        for (const auto& item : *mit) {
            if (!item.is_object())
                continue;
            auto id_it = item.find("id");
            std::string id;
            if (id_it != item.end() && parse_id_value(*id_it, id))
                apply_one(id, item);
        }
    }
}

static bool read_pack_manifest(const fs::path& dir, ExtraMissionPack& pack, std::string& reason)
{
    std::error_code ec;
    const fs::path manifest = dir / EXTRA_MANIFEST_FILE;
    if (!fs::is_regular_file(manifest, ec)) {
        reason = "no " + std::string(EXTRA_MANIFEST_FILE);
        return false;
    }

    std::string text;
    if (!read_text_file(manifest, EXTRA_MANIFEST_MAX_BYTES, text)) {
        reason = "cannot read " + std::string(EXTRA_MANIFEST_FILE) + " (missing or > 512 KB)";
        return false;
    }

    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        reason = std::string(EXTRA_MANIFEST_FILE) + " is not valid JSON";
        return false;
    }

    auto sv = j.find("schema_version");
    if (sv != j.end()) {
        if (!sv->is_number_integer()) {
            reason = "invalid \"schema_version\"";
            return false;
        }
        const int v = sv->get<int>();
        if (v < 1 || v > EXTRA_SCHEMA_VERSION) {
            reason = "unsupported \"schema_version\" " + std::to_string(v);
            return false;
        }
    }

    auto title_it = j.find("title");
    if (title_it == j.end() || !title_it->is_string() || title_it->get<std::string>().empty()) {
        reason = std::string(EXTRA_MANIFEST_FILE) + " has no \"title\"";
        return false;
    }
    pack.title = EXTRA_MISSIONS_utf8_to_display(title_it->get<std::string>());

    auto opt_str = [&](const nlohmann::json& obj, const char* key, std::string& out) {
        auto it = obj.find(key);
        if (it != obj.end() && it->is_string())
            out = EXTRA_MISSIONS_utf8_to_display(it->get<std::string>());
    };
    auto opt_bool = [](const nlohmann::json& obj, const char* key, bool def_val) -> bool {
        auto it = obj.find(key);
        return (it != obj.end() && it->is_boolean()) ? it->get<bool>() : def_val;
    };

    opt_str(j, "author", pack.author);
    opt_str(j, "description", pack.description);

    auto ord_it = j.find("order");
    pack.order = (ord_it != j.end() && ord_it->is_number_integer()) ? ord_it->get<int>() : 100;
    pack.save_progress = opt_bool(j, "save_progress", true);
    pack.carry_stats = opt_bool(j, "carry_stats", true);

    auto ss_it = j.find("starting_stats");
    if (ss_it != j.end())
        parse_stats_obj(*ss_it, pack.starting_stats);

    auto missions_it = j.find("missions");
    if (missions_it == j.end() || !missions_it->is_array() || missions_it->empty()) {
        reason = std::string(EXTRA_MANIFEST_FILE) + " has empty or missing \"missions\" array";
        return false;
    }

    std::unordered_set<std::string> seen_ids;
    for (const auto& mobj : *missions_it) {
        if (!mobj.is_object())
            continue;

        ExtraMissionEntry entry;
        auto id_it = mobj.find("id");
        if (id_it == mobj.end() || !parse_id_value(*id_it, entry.id))
            continue;
        if (!seen_ids.insert(entry.id).second) {
            fprintf(stderr, "%spack '%s': duplicate mission id '%s', skipped\n",
                EXTRA_LOG_PREFIX, pack.pack_id.c_str(), entry.id.c_str());
            continue;
        }

        auto file_it = mobj.find("file");
        if (file_it == mobj.end() || !file_it->is_string())
            continue;
        char norm_file[512];
        if (!EXTRA_MISSIONS_normalize_rel_path(file_it->get<std::string>().c_str(), norm_file, sizeof(norm_file))) {
            fprintf(stderr, "%spack '%s': mission '%s' has unsafe file path, skipped\n",
                EXTRA_LOG_PREFIX, pack.pack_id.c_str(), entry.id.c_str());
            continue;
        }
        entry.file = norm_file;
        const bool has_ucm_ext = entry.file.size() > 4
            && ascii_iequal(entry.file.substr(entry.file.size() - 4), ".ucm");
        if (!has_ucm_ext) {
            fprintf(stderr, "%spack '%s': mission '%s' file '%s' must end with '.ucm', skipped\n",
                EXTRA_LOG_PREFIX, pack.pack_id.c_str(), entry.id.c_str(), entry.file.c_str());
            continue;
        }
        if (std::count(entry.file.begin(), entry.file.end(), '/') > 1) {
            fprintf(stderr, "%spack '%s': warning: mission '%s' file '%s' has nested subdirectories (engine voice lookup expects one slash)\n",
                EXTRA_LOG_PREFIX, pack.pack_id.c_str(), entry.id.c_str(), entry.file.c_str());
        }

        auto par_it = mobj.find("parent");
        if (par_it != mobj.end() && !is_root_parent_token(*par_it)) {
            if (par_it->is_array()) {
                for (const auto& p : *par_it) {
                    if (is_root_parent_token(p))
                        continue;
                    std::string pid;
                    if (parse_id_value(p, pid))
                        entry.parents.push_back(std::move(pid));
                }
            } else {
                std::string pid;
                if (parse_id_value(*par_it, pid))
                    entry.parents.push_back(std::move(pid));
            }
        }

        opt_str(mobj, "title", entry.title);
        if (entry.title.empty())
            entry.title = EXTRA_MISSIONS_utf8_to_display(file_stem(entry.file));
        opt_str(mobj, "category", entry.category);
        opt_str(mobj, "briefing", entry.briefing);
        opt_str(mobj, "notes", entry.notes);

        auto bv_it = mobj.find("briefing_voice");
        if (bv_it != mobj.end() && bv_it->is_string() && !bv_it->get<std::string>().empty()) {
            char norm_bv[512];
            if (EXTRA_MISSIONS_normalize_rel_path(bv_it->get<std::string>().c_str(), norm_bv, sizeof(norm_bv)))
                entry.briefing_voice = norm_bv;
        }

        auto hb_it = mobj.find("has_balrog");
        if (hb_it != mobj.end() && hb_it->is_boolean())
            entry.has_balrog = hb_it->get<bool>();

        auto hn_it = mobj.find("has_bane");
        if (hn_it != mobj.end() && hn_it->is_boolean())
            entry.has_bane = hn_it->get<bool>();

        entry.is_semtex = opt_bool(mobj, "is_semtex", false);
        entry.violence = opt_bool(mobj, "violence", true);

        auto mm_it = mobj.find("music_mode");
        if (mm_it != mobj.end() && mm_it->is_string())
            entry.music_mode = parse_music_mode(mm_it->get<std::string>());

        pack.missions.push_back(std::move(entry));
    }

    if (pack.missions.empty()) {
        reason = std::string(EXTRA_MANIFEST_FILE) + " contains no valid mission entries";
        return false;
    }

    pack.dir_utf8 = path_to_utf8(dir);
    while (!pack.dir_utf8.empty() && pack.dir_utf8.back() == '/')
        pack.dir_utf8.pop_back();

    apply_pack_localization_override(dir, pack);
    validate_parent_graph(pack);
    load_pack_save(pack);
    return true;
}

static void scan_packs_root(
    const fs::path& root,
    bool user_folder,
    std::vector<ExtraMissionPack>& out_packs,
    std::vector<std::string>& seen_names)
{
    std::error_code ec;
    if (!fs::is_directory(root, ec))
        return;

    std::vector<fs::path> dirs;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (it->is_directory(ec2))
            dirs.push_back(it->path());
    }
    std::sort(dirs.begin(), dirs.end());

    for (const fs::path& dir : dirs) {
        const std::string id = path_to_utf8(dir.filename());
        bool already_seen = false;
        for (const std::string& s : seen_names) {
            if (ascii_iequal(s, id)) {
                already_seen = true;
                break;
            }
        }
        // User root wins on collision, even if its copy was broken/skipped.
        if (already_seen)
            continue;
        seen_names.push_back(id);

        const char* why = nullptr;
        std::string reason;
        ExtraMissionPack pack;
        pack.pack_id = id;
        pack.user_folder = user_folder;

        if (!check_pack_id(id, &why))
            reason = why;
        else
            read_pack_manifest(dir, pack, reason);

        if (!reason.empty()) {
            fprintf(stderr, "%sskipped '%s': %s\n", EXTRA_LOG_PREFIX, path_to_utf8(dir).c_str(), reason.c_str());
            continue;
        }
        out_packs.push_back(std::move(pack));
    }
}

// ---------------------------------------------------------------------------
// Vanilla RAM snapshot & restore
// ---------------------------------------------------------------------------

static void snapshot_vanilla_stats(VanillaStatsSnapshot& snap)
{
    snap.valid = true;
    snap.darci_strength = the_game.DarciStrength;
    snap.darci_constitution = the_game.DarciConstitution;
    snap.darci_skill = the_game.DarciSkill;
    snap.darci_stamina = the_game.DarciStamina;
    snap.roper_strength = the_game.RoperStrength;
    snap.roper_constitution = the_game.RoperConstitution;
    snap.roper_skill = the_game.RoperSkill;
    snap.roper_stamina = the_game.RoperStamina;
    snap.darci_dead_civ_warnings = the_game.DarciDeadCivWarnings;
}

static void restore_vanilla_stats(VanillaStatsSnapshot& snap)
{
    if (!snap.valid)
        return;
    the_game.DarciStrength = snap.darci_strength;
    the_game.DarciConstitution = snap.darci_constitution;
    the_game.DarciSkill = snap.darci_skill;
    the_game.DarciStamina = snap.darci_stamina;
    the_game.RoperStrength = snap.roper_strength;
    the_game.RoperConstitution = snap.roper_constitution;
    the_game.RoperSkill = snap.roper_skill;
    the_game.RoperStamina = snap.roper_stamina;
    the_game.DarciDeadCivWarnings = snap.darci_dead_civ_warnings;
    snap.valid = false;
}

static ExtraMissionPack* find_pack_mut(const std::string& pack_id)
{
    for (ExtraMissionPack& p : s_packs) {
        if (ascii_iequal(p.pack_id, pack_id))
            return &p;
    }
    return nullptr;
}

static uint32_t fnv1a_32(const std::string& s)
{
    uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

static std::string sanitize_qs_part(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (char c : in) {
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        out.push_back(ok ? c : '_');
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// Internal helpers shared with extra_missions_ucm.cpp & extra_missions_ui.cpp
// ---------------------------------------------------------------------------

bool EXTRA_MISSIONS_normalize_rel_path(const char* in, char* out, size_t out_size)
{
    if (!in || !out || out_size == 0)
        return false;

    // Copy converting '\' -> '/'.
    char tmp[512];
    size_t len = 0;
    for (const char* p = in; *p; p++) {
        if (len + 1 >= sizeof(tmp))
            return false;
        char c = (*p == '\\') ? '/' : *p;
        if ((unsigned char)c < 0x20)
            return false;
        tmp[len++] = c;
    }
    tmp[len] = '\0';

    // Reject absolute paths (leading '/', UNC '//', or Windows drive letter 'C:...').
    const char* s = tmp;
    if (s[0] == '/')
        return false;
    if (s[0] && s[1] == ':')
        return false;

    // Strip any leading "./" prefixes.
    while (s[0] == '.' && s[1] == '/')
        s += 2;
    if (s[0] == '\0' || s[0] == '/')
        return false;

    // Walk components: collapse redundant slashes, reject ".." and ':' anywhere.
    size_t w = 0;
    const char* cur = s;
    while (*cur) {
        while (*cur == '/')
            cur++;
        if (!*cur)
            break;
        const char* seg_start = cur;
        while (*cur && *cur != '/') {
            if (*cur == ':')
                return false;
            cur++;
        }
        const size_t seg_len = (size_t)(cur - seg_start);
        if (seg_len == 2 && seg_start[0] == '.' && seg_start[1] == '.')
            return false;
        if (seg_len == 1 && seg_start[0] == '.')
            continue;
        if (w > 0) {
            if (w + 1 >= out_size)
                return false;
            out[w++] = '/';
        }
        if (w + seg_len >= out_size)
            return false;
        memcpy(out + w, seg_start, seg_len);
        w += seg_len;
    }

    if (w == 0)
        return false;
    out[w] = '\0';
    return true;
}

std::string EXTRA_MISSIONS_utf8_to_display(const std::string& utf8)
{
    const bool has_mod = (LOC_active_mod()[0] != '\0');
    std::string out;
    out.reserve(utf8.size());

    size_t i = 0;
    while (i < utf8.size()) {
        const uint32_t cp = decode_utf8(utf8, i);
        if (cp < 0x80) {
            out.push_back((char)cp);
            continue;
        }
        // Common typographic punctuation -> crisp ASCII equivalents.
        switch (cp) {
        case 0x00A0:
            out.push_back(' ');
            continue;
        case 0x2018:
        case 0x2019:
            out.push_back('\'');
            continue;
        case 0x201C:
        case 0x201D:
        case 0x00AB:
        case 0x00BB:
            out.push_back('"');
            continue;
        case 0x2013:
        case 0x2014:
            out.push_back('-');
            continue;
        case 0x2026:
            out += "...";
            continue;
        default:
            break;
        }

        if (has_mod) {
            const int b = unicode_to_cp1251(cp);
            if (b >= 0x80 && LOC_font2d_mapped((CBYTE)b)) {
                out.push_back((char)(unsigned char)b);
                continue;
            }
        }
        out.push_back('?');
    }
    return out;
}

void EXTRA_MISSIONS_refresh_packs(void)
{
    std::string prev_pack_id;
    if (s_selected_pack >= 0 && s_selected_pack < (int)s_packs.size())
        prev_pack_id = s_packs[(size_t)s_selected_pack].pack_id;

    s_packs.clear();
    EXTRA_MISSIONS_clear_ucm_cache();
    s_discovered = true;

    if (!g_feature_flags.ext_extra_missions)
        return;

    std::vector<std::string> seen;
    const char* user_root = USERDATA_root();
    if (user_root && user_root[0])
        scan_packs_root(path_from_utf8(user_root) / EXTRA_MISSIONS_DIR, true, s_packs, seen);
    scan_packs_root(fs::path(EXTRA_MISSIONS_DIR), false, s_packs, seen);

    std::sort(s_packs.begin(), s_packs.end(), [](const ExtraMissionPack& a, const ExtraMissionPack& b) {
        if (a.order != b.order)
            return a.order < b.order;
        const int tc = ascii_icmp(a.title, b.title);
        if (tc != 0)
            return tc < 0;
        return ascii_icmp(a.pack_id, b.pack_id) < 0;
    });

    s_selected_pack = 0;
    if (!prev_pack_id.empty()) {
        for (size_t i = 0; i < s_packs.size(); i++) {
            if (ascii_iequal(s_packs[i].pack_id, prev_pack_id)) {
                s_selected_pack = (int)i;
                break;
            }
        }
    }
}

const std::vector<ExtraMissionPack>& EXTRA_MISSIONS_get_packs(void)
{
    if (!s_discovered)
        EXTRA_MISSIONS_refresh_packs();
    return s_packs;
}

bool EXTRA_MISSIONS_is_mission_unlocked(const ExtraMissionPack& pack, const ExtraMissionEntry& mission)
{
    if (mission.parents.empty())
        return true;
    for (const std::string& pid : mission.parents) {
        if (pack.save.completed.find(pid) == pack.save.completed.end())
            return false;
    }
    return true;
}

bool EXTRA_MISSIONS_is_mission_completed(const ExtraMissionPack& pack, const ExtraMissionEntry& mission)
{
    return pack.save.completed.find(mission.id) != pack.save.completed.end();
}

std::vector<size_t> EXTRA_MISSIONS_unlocked_indices(const ExtraMissionPack& pack)
{
    std::vector<size_t> result;
    result.reserve(pack.missions.size());
    for (size_t i = 0; i < pack.missions.size(); i++) {
        if (EXTRA_MISSIONS_is_mission_unlocked(pack, pack.missions[i]))
            result.push_back(i);
    }
    return result;
}

int EXTRA_MISSIONS_selected_pack_index(void)
{
    return s_selected_pack;
}

void EXTRA_MISSIONS_set_selected_pack_index(int index)
{
    if (s_packs.empty()) {
        s_selected_pack = 0;
        return;
    }
    s_selected_pack = std::clamp(index, 0, (int)s_packs.size() - 1);
}

int EXTRA_MISSIONS_selected_mission_cursor(void)
{
    return s_selected_mission;
}

void EXTRA_MISSIONS_set_selected_mission_cursor(int cursor)
{
    const ExtraMissionPack* pack = EXTRA_MISSIONS_current_pack();
    if (!pack) {
        s_selected_mission = 0;
        return;
    }
    const std::vector<size_t> unlocked = EXTRA_MISSIONS_unlocked_indices(*pack);
    if (unlocked.empty()) {
        s_selected_mission = 0;
        return;
    }
    s_selected_mission = std::clamp(cursor, 0, (int)unlocked.size() - 1);
}

const ExtraMissionPack* EXTRA_MISSIONS_current_pack(void)
{
    if (!s_discovered)
        EXTRA_MISSIONS_refresh_packs();
    if (s_packs.empty())
        return nullptr;
    if (s_selected_pack < 0 || s_selected_pack >= (int)s_packs.size())
        s_selected_pack = 0;
    return &s_packs[(size_t)s_selected_pack];
}

const ExtraMissionEntry* EXTRA_MISSIONS_current_mission(void)
{
    const ExtraMissionPack* pack = EXTRA_MISSIONS_current_pack();
    if (!pack)
        return nullptr;
    const std::vector<size_t> unlocked = EXTRA_MISSIONS_unlocked_indices(*pack);
    if (unlocked.empty())
        return nullptr;
    if (s_selected_mission < 0 || s_selected_mission >= (int)unlocked.size())
        s_selected_mission = std::clamp(s_selected_mission, 0, (int)unlocked.size() - 1);
    return &pack->missions[unlocked[(size_t)s_selected_mission]];
}

void EXTRA_MISSIONS_set_preview_pack_dir(const std::string& dir_utf8)
{
    s_preview_pack_dir = dir_utf8;
}

void EXTRA_MISSIONS_clear_preview_pack_dir(void)
{
    s_preview_pack_dir.clear();
}

// ---------------------------------------------------------------------------
// Public API (missions/extra_missions.h)
// ---------------------------------------------------------------------------

bool EXTRA_MISSIONS_is_active(void)
{
    return g_feature_flags.ext_extra_missions && s_session.active;
}

bool EXTRA_MISSIONS_resolve_asset(const char* rel_path, char* out, size_t out_size)
{
    if (!g_feature_flags.ext_extra_missions || !rel_path || !out || out_size == 0)
        return false;

    const std::string* active_dir = nullptr;
    if (s_session.active && !s_session.pack_dir_utf8.empty())
        active_dir = &s_session.pack_dir_utf8;
    else if (!s_preview_pack_dir.empty())
        active_dir = &s_preview_pack_dir;
    else
        return false;

    char norm[512];
    if (!EXTRA_MISSIONS_normalize_rel_path(rel_path, norm, sizeof(norm)))
        return false;

    // Never allow a pack overlay to shadow player save data (vanilla .wag, quicksaves, pack .json).
    if (oc_strnicmp(norm, "saves/", 6) == 0)
        return false;

    char candidate[512];
    const int n = snprintf(candidate, sizeof(candidate), "%s/%s", active_dir->c_str(), norm);
    if (n <= 0 || n >= (int)sizeof(candidate))
        return false;

    char resolved[512];
    FILE_resolve_ci(candidate, resolved, sizeof(resolved));

    std::error_code ec;
    if (!fs::is_regular_file(path_from_utf8(resolved), ec))
        return false;

    const size_t rlen = strlen(resolved);
    if (rlen + 1 > out_size)
        return false;
    memcpy(out, resolved, rlen + 1);
    return true;
}

bool EXTRA_MISSIONS_quicksave_tag(char* out, size_t out_size)
{
    if (!EXTRA_MISSIONS_is_active() || !out || out_size < 4)
        return false;

    const std::string p = sanitize_qs_part(s_session.pack_id);
    const std::string m = sanitize_qs_part(s_session.mission_id);
    const size_t max_chars = out_size - 1;

    std::string full = "m_" + p + "_" + m;
    if (full.size() <= max_chars) {
        memcpy(out, full.c_str(), full.size() + 1);
        return true;
    }

    // Long pack/mission IDs: keep recognizable prefix + 4-hex-char hash suffix
    // so two missions in the same pack cannot collide on the same save file.
    const uint32_t h = fnv1a_32(s_session.pack_id + "\x1f" + s_session.mission_id) & 0xFFFFu;
    char hash_buf[8];
    snprintf(hash_buf, sizeof(hash_buf), "_%04x", (unsigned)h);
    const size_t avail = (max_chars > 7) ? (max_chars - 7) : 0; // "m_" (2) + "_XXXX" (5)
    const size_t m_keep = std::min(m.size(), std::max<size_t>(avail / 2, 1));
    const size_t p_keep = (avail > m_keep + 1) ? std::min(p.size(), avail - m_keep - 1) : 0;

    std::string compact = "m_";
    if (p_keep > 0) {
        compact.append(p, 0, p_keep);
        compact.push_back('_');
    }
    compact.append(m, 0, m_keep);
    compact.append(hash_buf);
    if (compact.size() > max_chars)
        compact.resize(max_chars);

    memcpy(out, compact.c_str(), compact.size() + 1);
    return true;
}

static bool launch_mission_entry(const ExtraMissionPack& pack, const ExtraMissionEntry& mission, const UcmMetadata& meta)
{
    if (!meta.can_launch)
        return false;

    // Snapshot vanilla RAM stats before applying pack stats.
    snapshot_vanilla_stats(s_session.vanilla_snapshot);

    const ExtraMissionStats& darci_src = (pack.save_progress && pack.carry_stats)
        ? pack.save.darci
        : pack.starting_stats;
    const ExtraMissionStats& roper_src = (pack.save_progress && pack.carry_stats)
        ? pack.save.roper
        : pack.starting_stats;

    the_game.DarciStrength = darci_src.strength;
    the_game.DarciConstitution = darci_src.constitution;
    the_game.DarciSkill = darci_src.skill;
    the_game.DarciStamina = darci_src.stamina;
    the_game.RoperStrength = roper_src.strength;
    the_game.RoperConstitution = roper_src.constitution;
    the_game.RoperSkill = roper_src.skill;
    the_game.RoperStamina = roper_src.stamina;
    the_game.DarciDeadCivWarnings = 0;

    // Configure level-loader globals cleanly without touching mission_launch.
    // Ensure at least one '/' so legacy get_level_word() / playing_level() never scan past NUL.
    if (mission.file.find('/') == std::string::npos)
        snprintf(STARTSCR_mission, _MAX_PATH, "./%s", mission.file.c_str());
    else
        snprintf(STARTSCR_mission, _MAX_PATH, "%s", mission.file.c_str());

    const bool balrog = mission.has_balrog.has_value() ? *mission.has_balrog : meta.has_balrog;
    const bool bane = mission.has_bane.has_value() ? *mission.has_bane : meta.has_bane;

    this_level_has_the_balrog = balrog ? UC_TRUE : UC_FALSE;
    this_level_has_bane = bane ? UC_TRUE : UC_FALSE;
    DONT_load = 0;
    is_semtex = mission.is_semtex ? 1 : 0;
    VIOLENCE = mission.violence ? UC_TRUE : UC_FALSE;
    MUSIC_bodge_code = mission.music_mode;

    s_session.active = true;
    s_session.pack_id = pack.pack_id;
    s_session.pack_dir_utf8 = pack.dir_utf8;
    s_session.mission_id = mission.id;
    s_preview_pack_dir.clear();

    menu_state.stackpos = 0;
    menu_thrash = 0;
    return true;
}

bool EXTRA_MISSIONS_launch_selected(void)
{
    if (!g_feature_flags.ext_extra_missions || menu_state.mode != FE_EXTRA_BRIEF)
        return false;

    const ExtraMissionPack* pack = EXTRA_MISSIONS_current_pack();
    const ExtraMissionEntry* mission = EXTRA_MISSIONS_current_mission();
    if (!pack || !mission)
        return false;

    const UcmMetadata& meta = EXTRA_MISSIONS_inspect_ucm(pack->dir_utf8, mission->file, mission->briefing_voice);
    return launch_mission_entry(*pack, *mission, meta);
}

void EXTRA_MISSIONS_parse_cli(int argc, char* argv[])
{
    s_cli_pending = false;
    s_cli_pack_id.clear();
    s_cli_mission_id.clear();

    if (!g_feature_flags.ext_extra_missions || argc <= 1 || !argv)
        return;

    std::string pack_arg;
    std::string mission_arg;
    bool saw_extra_flag = false;

    auto parse_combined = [&](const char* val) {
        saw_extra_flag = true;
        if (!val || !val[0])
            return;
        const char* colon = strchr(val, ':');
        if (!colon || colon == val || colon[1] == '\0') {
            fprintf(stderr, "%sinvalid --extra-mission value '%s' (expected <pack_id>:<mission_id>)\n",
                EXTRA_LOG_PREFIX, val);
            return;
        }
        pack_arg.assign(val, (size_t)(colon - val));
        mission_arg.assign(colon + 1);
    };

    for (int i = 1; i < argc; i++) {
        const char* arg = argv[i];
        if (!arg)
            continue;
        if (strcmp(arg, "--extra-mission") == 0) {
            if (i + 1 < argc)
                parse_combined(argv[++i]);
            else
                parse_combined("");
        } else if (strncmp(arg, "--extra-mission=", 16) == 0) {
            parse_combined(arg + 16);
        } else if (strcmp(arg, "--pack") == 0) {
            saw_extra_flag = true;
            if (i + 1 < argc && argv[i + 1])
                pack_arg = argv[++i];
        } else if (strncmp(arg, "--pack=", 7) == 0) {
            saw_extra_flag = true;
            pack_arg = arg + 7;
        } else if (strcmp(arg, "--mission") == 0) {
            saw_extra_flag = true;
            if (i + 1 < argc && argv[i + 1])
                mission_arg = argv[++i];
        } else if (strncmp(arg, "--mission=", 10) == 0) {
            saw_extra_flag = true;
            mission_arg = arg + 10;
        }
    }

    if (!pack_arg.empty() && !mission_arg.empty()) {
        s_cli_pack_id = std::move(pack_arg);
        s_cli_mission_id = std::move(mission_arg);
        s_cli_pending = true;
    } else if (saw_extra_flag) {
        fprintf(stderr, "%sCLI launch requires both pack and mission (--extra-mission <pack>:<mission> or --pack <pack> --mission <mission>)\n",
            EXTRA_LOG_PREFIX);
    }
}

bool EXTRA_MISSIONS_cli_pending(void)
{
    return g_feature_flags.ext_extra_missions && s_cli_pending;
}

bool EXTRA_MISSIONS_try_cli_launch(void)
{
    if (!g_feature_flags.ext_extra_missions || !s_cli_pending)
        return false;

    s_cli_pending = false;

    EXTRA_MISSIONS_refresh_packs();

    int pack_idx = -1;
    for (size_t i = 0; i < s_packs.size(); i++) {
        if (ascii_iequal(s_packs[i].pack_id, s_cli_pack_id)) {
            pack_idx = (int)i;
            break;
        }
    }
    if (pack_idx < 0) {
        fprintf(stderr, "%sCLI launch failed: pack '%s' not found in mission/\n",
            EXTRA_LOG_PREFIX, s_cli_pack_id.c_str());
        return false;
    }

    const ExtraMissionPack& pack = s_packs[(size_t)pack_idx];
    const ExtraMissionEntry* mission = nullptr;
    for (const ExtraMissionEntry& m : pack.missions) {
        if (m.id == s_cli_mission_id) {
            mission = &m;
            break;
        }
    }
    if (!mission) {
        for (const ExtraMissionEntry& m : pack.missions) {
            if (ascii_iequal(m.id, s_cli_mission_id)) {
                mission = &m;
                break;
            }
        }
    }
    if (!mission) {
        fprintf(stderr, "%sCLI launch failed: mission '%s' not found in pack '%s'\n",
            EXTRA_LOG_PREFIX, s_cli_mission_id.c_str(), pack.pack_id.c_str());
        return false;
    }

    s_selected_pack = pack_idx;
    const std::vector<size_t> unlocked = EXTRA_MISSIONS_unlocked_indices(pack);
    int unlocked_cursor = -1;
    for (size_t i = 0; i < unlocked.size(); i++) {
        if (pack.missions[unlocked[i]].id == mission->id) {
            unlocked_cursor = (int)i;
            break;
        }
    }
    s_selected_mission = (unlocked_cursor >= 0) ? unlocked_cursor : 0;

    const UcmMetadata& meta = EXTRA_MISSIONS_inspect_ucm(pack.dir_utf8, mission->file, mission->briefing_voice);
    if (!meta.can_launch) {
        fprintf(stderr, "%sCLI launch blocked for '%s:%s' (%s): %s\n",
            EXTRA_LOG_PREFIX,
            pack.pack_id.c_str(),
            mission->id.c_str(),
            mission->file.c_str(),
            !meta.file_exists ? "file not found" : (meta.is_stub ? "invalid stub" : "missing map (.iam)"));

        // If unlocked, land on FE_EXTRA_BRIEF so the error is immediately visible;
        // otherwise stay on FE_MAINMENU cleanly.
        if (unlocked_cursor >= 0) {
            menu_state.stack[0].mode = FE_MAINMENU;
            menu_state.stack[0].selected = 3;
            menu_state.stack[0].scroll = 0;
            menu_state.stack[0].title = NULL;
            menu_state.stack[1].mode = FE_EXTRA_PACKS;
            menu_state.stack[1].selected = 0;
            menu_state.stack[1].scroll = 0;
            menu_state.stack[1].title = LOC_own_menu("Extra Mission");
            menu_state.stack[2].mode = FE_EXTRA_MISSIONS;
            menu_state.stack[2].selected = 0;
            menu_state.stack[2].scroll = 0;
            menu_state.stack[2].title = NULL;
            menu_state.stackpos = 3;
            menu_state.mode = -1;
            FRONTEND_mode(FE_EXTRA_BRIEF, UC_FALSE);
            fade_state = 63;
            fade_mode = 0;
            FRONTEND_stop_xition();
        }
        return false;
    }

    fprintf(stderr, "%sCLI launching '%s:%s' (%s)\n",
        EXTRA_LOG_PREFIX, pack.pack_id.c_str(), mission->id.c_str(), mission->file.c_str());
    return launch_mission_entry(pack, *mission, meta);
}

bool EXTRA_MISSIONS_on_level_won(void)
{
    if (!EXTRA_MISSIONS_is_active())
        return false;

    ExtraMissionPack* pack = find_pack_mut(s_session.pack_id);
    if (pack && pack->save_progress) {
        pack->save.completed.insert(s_session.mission_id);

        if (pack->carry_stats && !g_bPunishMePleaseICheatedOnThisLevel) {
            Thing* p_player_thing = (NET_PLAYER(0) != NULL) ? NET_PLAYER(0) : nullptr;
            if (p_player_thing && p_player_thing->Genus.Player) {
                Player* pl = p_player_thing->Genus.Player;
                // EWAY_create_player() initializes both Darci and Roper from the_game.Darci*,
                // whereas Cop/Thug start at 0 — only credit carry-over deltas for Darci/Roper.
                if (pl->PlayerType == PLAYER_DARCI || pl->PlayerType == PLAYER_ROPER) {
                    std::array<UBYTE, 4>& best = pack->save.best_found[s_session.mission_id];
                    auto apply_delta = [](UBYTE end_val, UBYTE start_val, UBYTE& dst_stat, UBYTE& best_slot) {
                        const int64_t found = std::max<int64_t>(0, (int64_t)end_val - (int64_t)start_val);
                        if (found > (int64_t)best_slot) {
                            const int64_t gain = found - (int64_t)best_slot;
                            dst_stat = clamp_stat((int64_t)dst_stat + gain);
                            best_slot = clamp_stat(found);
                        }
                    };
                    apply_delta(pl->Constitution, the_game.DarciConstitution, pack->save.darci.constitution, best[0]);
                    apply_delta(pl->Strength, the_game.DarciStrength, pack->save.darci.strength, best[1]);
                    apply_delta(pl->Stamina, the_game.DarciStamina, pack->save.darci.stamina, best[2]);
                    apply_delta(pl->Skill, the_game.DarciSkill, pack->save.darci.skill, best[3]);
                    pack->save.roper = pack->save.darci;
                }
            }
        }

        write_pack_save(*pack);
    }

    restore_vanilla_stats(s_session.vanilla_snapshot);

    s_return_to_missions = true;
    s_return_pack_id = s_session.pack_id;
    s_return_mission_id = s_session.mission_id;
    s_session.active = false;
    s_preview_pack_dir.clear();
    return true;
}

bool EXTRA_MISSIONS_on_level_lost(void)
{
    if (!EXTRA_MISSIONS_is_active())
        return false;

    restore_vanilla_stats(s_session.vanilla_snapshot);

    s_return_to_missions = true;
    s_return_pack_id = s_session.pack_id;
    s_return_mission_id = s_session.mission_id;
    s_session.active = false;
    s_preview_pack_dir.clear();
    return true;
}

bool EXTRA_MISSIONS_on_frontend_init(void)
{
    s_preview_pack_dir.clear();
    if (!g_feature_flags.ext_extra_missions || !s_return_to_missions)
        return false;

    s_return_to_missions = false;

    if (!s_discovered)
        EXTRA_MISSIONS_refresh_packs();

    // Locate the pack we just played (by pack_id) and restore its mission cursor.
    int pack_idx = -1;
    for (size_t i = 0; i < s_packs.size(); i++) {
        if (ascii_iequal(s_packs[i].pack_id, s_return_pack_id)) {
            pack_idx = (int)i;
            break;
        }
    }

    if (pack_idx < 0) {
        return false;
    }

    s_selected_pack = pack_idx;
    const ExtraMissionPack& pack = s_packs[(size_t)pack_idx];
    const std::vector<size_t> unlocked = EXTRA_MISSIONS_unlocked_indices(pack);
    for (size_t i = 0; i < unlocked.size(); i++) {
        if (pack.missions[unlocked[i]].id == s_return_mission_id) {
            s_selected_mission = (int)i;
            break;
        }
    }
    if (!unlocked.empty())
        s_selected_mission = std::clamp(s_selected_mission, 0, (int)unlocked.size() - 1);
    else
        s_selected_mission = 0;

    // Rebuild menu stack so ESC goes FE_EXTRA_MISSIONS -> FE_EXTRA_PACKS -> FE_MAINMENU (at index 3).
    menu_state.stack[0].mode = FE_MAINMENU;
    menu_state.stack[0].selected = 3;
    menu_state.stack[0].scroll = 0;
    menu_state.stack[0].title = NULL;

    menu_state.stack[1].mode = FE_EXTRA_PACKS;
    menu_state.stack[1].selected = 0;
    menu_state.stack[1].scroll = 0;
    menu_state.stack[1].title = LOC_own_menu("Extra Mission");

    menu_state.stackpos = 2;
    menu_state.mode = -1;
    FRONTEND_mode(FE_EXTRA_MISSIONS, UC_FALSE);
    return true;
}
