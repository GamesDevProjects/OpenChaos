// Extra Missions & Custom Campaign Pack core: pack discovery, pack.json parser,
// parent-based progression, per-pack save persistence, vanilla RAM isolation,
// asset overlay resolver, and mission launch/return lifecycle.

#define EXTRA_MISSIONS_INTERNAL
#include "missions/extra_missions.h"
#include "missions/extra_missions_ucm.h"

#include "feature_flags.h"
#include "assets/texture.h" // TEXTURE_invalidate_world_cache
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
#include <cstdlib>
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

// ---------------------------------------------------------------------------
// Darcis Shield / Urban Chaos .sty storyboard discovery & parser
// ---------------------------------------------------------------------------

static std::string trim_hws(const std::string& s)
{
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t'))
        start++;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t'))
        end--;
    return s.substr(start, end - start);
}

static std::string trim_leading_hws(const std::string& s)
{
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t'))
        start++;
    return s.substr(start);
}

static std::string humanize_pack_id(const std::string& pack_id)
{
    std::string out;
    out.reserve(pack_id.size());
    bool cap_next = true;
    bool prev_space = true;
    for (char c : pack_id) {
        if (c == '_' || c == '-' || c == ' ') {
            if (!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
            cap_next = true;
            continue;
        }
        if (cap_next && c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        out.push_back(c);
        cap_next = false;
        prev_space = false;
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out.empty() ? pack_id : out;
}

static bool parse_int_strict(const std::string& s, int& out)
{
    const std::string t = trim_hws(s);
    if (t.empty())
        return false;
    char* endp = nullptr;
    const long v = strtol(t.c_str(), &endp, 10);
    if (!endp || endp == t.c_str() || *endp != '\0')
        return false;
    out = (int)v;
    return true;
}

static void append_utf8_cp(std::string& out, uint32_t cp)
{
    if (cp < 0x80u) {
        out.push_back((char)cp);
    } else if (cp < 0x800u) {
        out.push_back((char)(0xC0u | (cp >> 6)));
        out.push_back((char)(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back((char)(0xE0u | (cp >> 12)));
        out.push_back((char)(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back((char)(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back((char)(0xF0u | (cp >> 18)));
        out.push_back((char)(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back((char)(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back((char)(0x80u | (cp & 0x3Fu)));
    }
}

static bool is_valid_utf8(const std::string& s)
{
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x80u) {
            i++;
            continue;
        }
        if (decode_utf8(s, i) == 0xFFFDu)
            return false;
    }
    return true;
}

static std::string cp1252_to_utf8(const std::string& raw)
{
    static constexpr uint16_t kCp1252Ext[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    };

    std::string out;
    out.reserve(raw.size() + 16);
    for (unsigned char b : raw) {
        if (b < 0x80u) {
            out.push_back((char)b);
        } else if (b < 0xA0u) {
            append_utf8_cp(out, kCp1252Ext[b - 0x80u]);
        } else {
            append_utf8_cp(out, (uint32_t)b);
        }
    }
    return out;
}

static std::string sty_text_to_display(const std::string& raw)
{
    bool has_high_bit = false;
    for (unsigned char c : raw) {
        if (c >= 0x80u) {
            has_high_bit = true;
            break;
        }
    }
    if (!has_high_bit)
        return raw;
    if (is_valid_utf8(raw))
        return EXTRA_MISSIONS_utf8_to_display(raw);
    return EXTRA_MISSIONS_utf8_to_display(cp1252_to_utf8(raw));
}

// Vanilla / Darcis Shield AudioFileLookup table: maps ObjID -> talk2/<wav>.
// Used ONLY when that .wav exists inside the pack folder itself (never falls
// back to retail campaign briefing audio).
static const char* sty_briefing_audio_for_obj_id(int obj_id)
{
    switch (obj_id) {
    case 6:
        return "talk2/policem1.wav";
    case 9:
        return "talk2/policem2.wav";
    case 12:
        return "talk2/policem3.wav";
    case 14:
        return "talk2/policem4.wav";
    case 15:
        return "talk2/policem5.wav";
    case 16:
        return "talk2/policem6.wav";
    case 17:
        return "talk2/policem7.wav";
    case 18:
        return "talk2/policem8.wav";
    case 19:
        return "talk2/policem9.wav";
    case 20:
        return "talk2/policem10.wav";
    case 21:
        return "talk2/policem11.wav";
    case 22:
        return "talk2/policem12.wav";
    case 23:
        return "talk2/policem13.wav";
    case 24:
        return "talk2/policem14.wav";
    case 25:
        return "talk2/policem15.wav";
    case 26:
        return "talk2/policem16.wav";
    case 27:
        return "talk2/policem17.wav";
    case 28:
        return "talk2/policem18.wav";
    case 29:
        return "talk2/roperm19.wav";
    case 30:
        return "talk2/roperm20.wav";
    case 31:
        return "talk2/roperm21.wav";
    case 32:
        return "talk2/roperm23.wav";
    case 33:
        return "talk2/roperm24.wav";
    default:
        return nullptr;
    }
}

static bool pack_local_file_exists(const std::string& pack_dir_utf8, const std::string& rel_path)
{
    if (pack_dir_utf8.empty() || rel_path.empty())
        return false;
    char norm[512];
    if (!EXTRA_MISSIONS_normalize_rel_path(rel_path.c_str(), norm, sizeof(norm)))
        return false;
    char candidate[512];
    const int n = snprintf(candidate, sizeof(candidate), "%s/%s", pack_dir_utf8.c_str(), norm);
    if (n <= 0 || n >= (int)sizeof(candidate))
        return false;
    char resolved[512];
    FILE_resolve_ci(candidate, resolved, sizeof(resolved));
    std::error_code ec;
    return fs::is_regular_file(path_from_utf8(resolved), ec);
}

static bool has_ext_ci(const std::string& name, const char* ext)
{
    const size_t elen = strlen(ext);
    return name.size() > elen && ascii_iequal(name.substr(name.size() - elen), ext);
}

static bool find_auto_storyboard(
    const fs::path& dir,
    const std::string& pack_id,
    fs::path& out_path,
    std::string& out_rel_label)
{
    std::error_code ec;
    fs::path data_dir;
    bool has_data_dir = false;
    std::vector<std::pair<std::string, fs::path>> data_stys;
    std::vector<std::pair<std::string, fs::path>> root_stys;

    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        const std::string name = path_to_utf8(it->path().filename());
        if (it->is_directory(ec2)) {
            if (!has_data_dir && ascii_iequal(name, "data")) {
                data_dir = it->path();
                has_data_dir = true;
            }
        } else if (it->is_regular_file(ec2) && has_ext_ci(name, ".sty")) {
            root_stys.emplace_back(name, it->path());
        }
    }

    if (has_data_dir) {
        std::error_code ec_d;
        for (fs::directory_iterator it(data_dir, ec_d), end; !ec_d && it != end; it.increment(ec_d)) {
            std::error_code ec2;
            if (!it->is_regular_file(ec2))
                continue;
            const std::string name = path_to_utf8(it->path().filename());
            if (has_ext_ci(name, ".sty"))
                data_stys.emplace_back("data/" + name, it->path());
        }
    }

    // Priority 1: data/urban.sty (case-insensitive)
    for (const auto& kv : data_stys) {
        if (ascii_iequal(kv.first, "data/urban.sty")) {
            out_rel_label = kv.first;
            out_path = kv.second;
            return true;
        }
    }

    // Priority 2: urban.sty in pack root (case-insensitive)
    for (const auto& kv : root_stys) {
        if (ascii_iequal(kv.first, "urban.sty")) {
            out_rel_label = kv.first;
            out_path = kv.second;
            return true;
        }
    }

    // Priority 3: any *.sty in data/ or pack root (alphabetical, warn if multiple)
    std::vector<std::pair<std::string, fs::path>> all_stys;
    all_stys.insert(all_stys.end(), data_stys.begin(), data_stys.end());
    all_stys.insert(all_stys.end(), root_stys.begin(), root_stys.end());
    if (all_stys.empty())
        return false;

    std::sort(all_stys.begin(), all_stys.end(), [](const auto& a, const auto& b) {
        return ascii_icmp(a.first, b.first) < 0;
    });
    if (all_stys.size() > 1) {
        fprintf(stderr, "%spack '%s': multiple .sty files found, using '%s'\n",
            EXTRA_LOG_PREFIX, pack_id.c_str(), all_stys[0].first.c_str());
    }
    out_rel_label = all_stys[0].first;
    out_path = all_stys[0].second;
    return true;
}

static bool try_parse_sty_version_comment(const std::string& trimmed, int& out_version)
{
    // Match "// Version N" (case-insensitive).
    size_t i = 0;
    if (trimmed.size() >= 2 && trimmed[0] == '/' && trimmed[1] == '/')
        i = 2;
    else if (!trimmed.empty() && trimmed[0] == ';')
        i = 1;
    else
        return false;

    while (i < trimmed.size() && (trimmed[i] == ' ' || trimmed[i] == '\t'))
        i++;
    if (i + 7 > trimmed.size())
        return false;
    if (oc_strnicmp(trimmed.c_str() + i, "version", 7) != 0)
        return false;
    i += 7;
    if (i < trimmed.size() && trimmed[i] != ' ' && trimmed[i] != '\t' && trimmed[i] != ':')
        return false;
    while (i < trimmed.size() && (trimmed[i] == ' ' || trimmed[i] == '\t' || trimmed[i] == ':'))
        i++;
    if (i >= trimmed.size() || trimmed[i] < '0' || trimmed[i] > '9')
        return false;
    int v = 0;
    while (i < trimmed.size() && trimmed[i] >= '0' && trimmed[i] <= '9') {
        v = v * 10 + (trimmed[i] - '0');
        i++;
    }
    if (v >= 1 && v <= 4) {
        out_version = v;
        return true;
    }
    return false;
}

static bool load_missions_from_sty(
    const fs::path& sty_path,
    const std::string& sty_label,
    ExtraMissionPack& pack,
    std::string& reason)
{
    std::string raw;
    if (!read_text_file(sty_path, EXTRA_MANIFEST_MAX_BYTES, raw)) {
        reason = "cannot read storyboard '" + sty_label + "' (missing or > 512 KB)";
        return false;
    }

    struct StyRawMission {
        int obj_id = 0;
        int group_id = 0;
        int parent = 0;
        int parent_is_group = 0;
        int district = -1;
        std::string file;
        std::string title;
        std::string briefing;
    };

    std::vector<std::string> districts;
    std::vector<ExtraDistrict> map_districts;
    std::vector<StyRawMission> raw_missions;
    std::unordered_set<int> seen_obj_ids;

    int sty_version = 4;
    bool in_districts = false;
    bool in_missions = true; // missions appear at top of .sty before [districts]

    // Split ONLY on '\n' (0x0A), stripping a single trailing '\r' from CRLF.
    // Never split on bare internal '\r' because Darcis Shield and vanilla urban.sty
    // encode multi-line briefing paragraphs using bare '\r'.
    size_t pos = 0;
    while (pos <= raw.size()) {
        const size_t nl = raw.find('\n', pos);
        size_t end = (nl == std::string::npos) ? raw.size() : nl;
        if (end > pos && raw[end - 1] == '\r')
            end--;

        const std::string line = raw.substr(pos, end - pos);
        const std::string trimmed = trim_hws(line);

        if (nl == std::string::npos)
            pos = raw.size() + 1;
        else
            pos = nl + 1;

        // Skip empty lines (or lines containing only whitespace / bare '\r').
        bool only_ws = true;
        for (char c : trimmed) {
            if (c != ' ' && c != '\t' && c != '\r') {
                only_ws = false;
                break;
            }
        }
        if (only_ws)
            continue;

        // Comments: "//" or ";"
        if ((trimmed.size() >= 2 && trimmed[0] == '/' && trimmed[1] == '/') || trimmed[0] == ';') {
            try_parse_sty_version_comment(trimmed, sty_version);
            continue;
        }

        // Section headers: [districts], [storyboard], [missions], [story]
        if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']') {
            in_districts = ascii_iequal(trimmed, "[districts]");
            in_missions = ascii_iequal(trimmed, "[storyboard]")
                || ascii_iequal(trimmed, "[missions]")
                || ascii_iequal(trimmed, "[story]");
            continue;
        }

        if (in_districts) {
            const size_t eq = trimmed.find('=');
            if (eq != std::string::npos) {
                const int d_id = (int)districts.size();
                const std::string d_name = trim_hws(trimmed.substr(0, eq));
                districts.push_back(d_name);

                // Parse map coordinates "Name=X,Y" matching FRONTEND_districts().
                const std::string coords = trim_hws(trimmed.substr(eq + 1));
                const size_t comma = coords.find(',');
                int mapx = 0;
                int mapy = 0;
                if (!d_name.empty() && comma != std::string::npos
                    && parse_int_strict(coords.substr(0, comma), mapx)
                    && parse_int_strict(coords.substr(comma + 1), mapy)
                    && mapx > 0 && mapy > 0) {
                    ExtraDistrict ed;
                    ed.id = d_id;
                    ed.name = sty_text_to_display(d_name);
                    ed.x = mapx - 16;
                    ed.y = mapy - 32;
                    map_districts.push_back(std::move(ed));
                }
            }
            continue;
        }

        if (!in_missions)
            continue;

        // Split mission line on ':'.
        std::vector<std::string> parts;
        size_t p = 0;
        while (true) {
            const size_t colon = line.find(':', p);
            if (colon == std::string::npos) {
                parts.push_back(line.substr(p));
                break;
            }
            parts.push_back(line.substr(p, colon - p));
            p = colon + 1;
        }

        size_t min_parts = 10;
        int idx_district = 6;
        size_t idx_fn = 7;
        size_t idx_title = 8;
        size_t idx_brief = 9;
        if (sty_version == 3) {
            min_parts = 9;
            idx_district = 5;
            idx_fn = 6;
            idx_title = 7;
            idx_brief = 8;
        } else if (sty_version == 2) {
            min_parts = 10;
            idx_district = -1;
            idx_fn = 5;
            idx_title = 8;
            idx_brief = 9;
        } else if (sty_version != 4) {
            min_parts = 8;
            idx_district = -1;
            idx_fn = 5;
            idx_title = 6;
            idx_brief = 7;
        }

        if (parts.size() + 1 < min_parts)
            continue;

        StyRawMission m;
        if (!parse_int_strict(parts[0], m.obj_id)
            || !parse_int_strict(parts[1], m.group_id)
            || !parse_int_strict(parts[2], m.parent)
            || !parse_int_strict(parts[3], m.parent_is_group)) {
            continue;
        }
        if (idx_district >= 0) {
            if (!parse_int_strict(parts[(size_t)idx_district], m.district))
                m.district = -1;
        }

        std::string fn = trim_hws(parts[idx_fn]);
        if (fn.empty())
            continue; // skip dummy root / placeholder rows with no .ucm

        if (fn.find('/') == std::string::npos && fn.find('\\') == std::string::npos)
            fn = "levels/" + fn;

        char norm_file[512];
        if (!EXTRA_MISSIONS_normalize_rel_path(fn.c_str(), norm_file, sizeof(norm_file))) {
            fprintf(stderr, "%spack '%s': storyboard mission %d has unsafe file path '%s', skipped\n",
                EXTRA_LOG_PREFIX, pack.pack_id.c_str(), m.obj_id, fn.c_str());
            continue;
        }
        m.file = norm_file;
        if (!has_ext_ci(m.file, ".ucm")) {
            fprintf(stderr, "%spack '%s': storyboard mission %d file '%s' must end with '.ucm', skipped\n",
                EXTRA_LOG_PREFIX, pack.pack_id.c_str(), m.obj_id, m.file.c_str());
            continue;
        }

        if (!seen_obj_ids.insert(m.obj_id).second) {
            fprintf(stderr, "%spack '%s': duplicate storyboard mission id %d, skipped\n",
                EXTRA_LOG_PREFIX, pack.pack_id.c_str(), m.obj_id);
            continue;
        }

        const std::string title_raw = trim_hws(parts[idx_title]);
        m.title = title_raw.empty()
            ? EXTRA_MISSIONS_utf8_to_display(file_stem(m.file))
            : sty_text_to_display(title_raw);

        std::string brief_raw;
        if (parts.size() > idx_brief) {
            brief_raw = parts[idx_brief];
            for (size_t k = idx_brief + 1; k < parts.size(); k++) {
                brief_raw.push_back(':');
                brief_raw += parts[k];
            }
            brief_raw = trim_leading_hws(brief_raw);
            for (char& ch : brief_raw) {
                if (ch == '\r' || ch == '@')
                    ch = '\n';
            }
            while (!brief_raw.empty() && (brief_raw.back() == ' ' || brief_raw.back() == '\t' || brief_raw.back() == '\n'))
                brief_raw.pop_back();
            m.briefing = sty_text_to_display(brief_raw);
        }

        raw_missions.push_back(std::move(m));
    }

    if (raw_missions.empty()) {
        reason = "storyboard '" + sty_label + "' contains no valid mission entries";
        return false;
    }

    std::unordered_map<int, std::vector<int>> group_members;
    for (const StyRawMission& m : raw_missions) {
        group_members[m.group_id].push_back(m.obj_id);
    }

    pack.is_storyboard = true;
    std::stable_sort(map_districts.begin(), map_districts.end(),
        [](const ExtraDistrict& a, const ExtraDistrict& b) { return a.x < b.x; });
    pack.districts = std::move(map_districts);

    pack.missions.clear();
    pack.missions.reserve(raw_missions.size());

    for (const StyRawMission& m : raw_missions) {
        ExtraMissionEntry entry;
        entry.id = std::to_string(m.obj_id);
        entry.file = m.file;
        entry.title = m.title;
        entry.briefing = m.briefing;
        entry.district_id = m.district;

        if (m.district >= 0 && (size_t)m.district < districts.size() && !districts[(size_t)m.district].empty())
            entry.category = sty_text_to_display(districts[(size_t)m.district]);

        if (m.parent_is_group != 0) {
            auto git = group_members.find(m.parent);
            if (git != group_members.end()) {
                for (int member_id : git->second) {
                    if (member_id != m.obj_id)
                        entry.parents.push_back(std::to_string(member_id));
                }
            }
        } else if (m.parent > 1 && m.parent != m.obj_id && seen_obj_ids.count(m.parent) > 0) {
            // Vanilla frontend.cpp initializes mission_hierarchy[1] = 3 (pre-completed),
            // so Parent <= 1 (or a missing placeholder parent) unlocks immediately.
            entry.parents.push_back(std::to_string(m.parent));
        }

        // Pack-local-only briefing audio lookup (never fall back to vanilla campaign audio).
        const std::string stem_brief = "talk2/" + file_stem(entry.file) + "_brief.wav";
        if (pack_local_file_exists(pack.dir_utf8, stem_brief)) {
            entry.briefing_voice = stem_brief;
        } else if (const char* std_wav = sty_briefing_audio_for_obj_id(m.obj_id)) {
            if (pack_local_file_exists(pack.dir_utf8, std_wav))
                entry.briefing_voice = std_wav;
        }

        pack.missions.push_back(std::move(entry));
    }

    return true;
}

static void apply_mission_json_fields(const nlohmann::json& mobj, ExtraMissionEntry& entry, bool is_override)
{
    auto opt_str = [&](const char* key, std::string& out) {
        auto it = mobj.find(key);
        if (it != mobj.end() && it->is_string())
            out = EXTRA_MISSIONS_utf8_to_display(it->get<std::string>());
    };

    auto par_it = mobj.find("parent");
    if (par_it != mobj.end()) {
        if (is_override)
            entry.parents.clear();
        if (!is_root_parent_token(*par_it)) {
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
    }

    opt_str("title", entry.title);
    if (entry.title.empty())
        entry.title = EXTRA_MISSIONS_utf8_to_display(file_stem(entry.file));
    opt_str("category", entry.category);
    opt_str("briefing", entry.briefing);
    opt_str("notes", entry.notes);

    auto bv_it = mobj.find("briefing_voice");
    if (bv_it != mobj.end() && bv_it->is_string()) {
        const std::string val = bv_it->get<std::string>();
        if (val.empty()) {
            entry.briefing_voice.clear();
        } else {
            char norm_bv[512];
            if (EXTRA_MISSIONS_normalize_rel_path(val.c_str(), norm_bv, sizeof(norm_bv)))
                entry.briefing_voice = norm_bv;
        }
    }

    auto hb_it = mobj.find("has_balrog");
    if (hb_it != mobj.end() && hb_it->is_boolean())
        entry.has_balrog = hb_it->get<bool>();

    auto hn_it = mobj.find("has_bane");
    if (hn_it != mobj.end() && hn_it->is_boolean())
        entry.has_bane = hn_it->get<bool>();

    auto sem_it = mobj.find("is_semtex");
    if (sem_it != mobj.end() && sem_it->is_boolean())
        entry.is_semtex = sem_it->get<bool>();
    else if (!is_override)
        entry.is_semtex = false;

    auto vio_it = mobj.find("violence");
    if (vio_it != mobj.end() && vio_it->is_boolean())
        entry.violence = vio_it->get<bool>();
    else if (!is_override)
        entry.violence = true;

    auto mm_it = mobj.find("music_mode");
    if (mm_it != mobj.end() && mm_it->is_string())
        entry.music_mode = parse_music_mode(mm_it->get<std::string>());
}

static bool read_pack_manifest(const fs::path& dir, ExtraMissionPack& pack, std::string& reason)
{
    pack.dir_utf8 = path_to_utf8(dir);
    while (!pack.dir_utf8.empty() && pack.dir_utf8.back() == '/')
        pack.dir_utf8.pop_back();

    std::error_code ec;
    const fs::path manifest = dir / EXTRA_MANIFEST_FILE;
    if (!fs::is_regular_file(manifest, ec)) {
        // Case C: no pack.json — auto-discover a Darcis Shield .sty storyboard.
        fs::path sty_path;
        std::string sty_rel;
        if (!find_auto_storyboard(dir, pack.pack_id, sty_path, sty_rel)) {
            reason = "no " + std::string(EXTRA_MANIFEST_FILE) + " or .sty storyboard";
            return false;
        }

        pack.title = EXTRA_MISSIONS_utf8_to_display(humanize_pack_id(pack.pack_id));
        pack.description = EXTRA_MISSIONS_utf8_to_display("Darcis Shield storyboard campaign (" + sty_rel + ")");
        pack.order = 100;
        pack.save_progress = true;
        pack.carry_stats = true;
        pack.show_metadata = false;

        if (!load_missions_from_sty(sty_path, sty_rel, pack, reason))
            return false;

        apply_pack_localization_override(dir, pack);
        validate_parent_graph(pack);
        load_pack_save(pack);
        return true;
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
    pack.show_metadata = opt_bool(j, "show_metadata", false);

    auto ss_it = j.find("starting_stats");
    if (ss_it != j.end())
        parse_stats_obj(*ss_it, pack.starting_stats);

    // Case B: pack.json references a .sty storyboard file (optional missions[] overrides).
    bool loaded_storyboard = false;
    auto sty_it = j.find("storyboard");
    if (sty_it != j.end() && sty_it->is_string() && !sty_it->get<std::string>().empty()) {
        char norm_sty[512];
        if (!EXTRA_MISSIONS_normalize_rel_path(sty_it->get<std::string>().c_str(), norm_sty, sizeof(norm_sty))) {
            reason = std::string(EXTRA_MANIFEST_FILE) + " has unsafe \"storyboard\" path";
            return false;
        }
        char candidate[512];
        const int n = snprintf(candidate, sizeof(candidate), "%s/%s", pack.dir_utf8.c_str(), norm_sty);
        if (n <= 0 || n >= (int)sizeof(candidate)) {
            reason = std::string(EXTRA_MANIFEST_FILE) + " \"storyboard\" path too long";
            return false;
        }
        char resolved[512];
        FILE_resolve_ci(candidate, resolved, sizeof(resolved));
        if (!load_missions_from_sty(path_from_utf8(resolved), norm_sty, pack, reason))
            return false;
        loaded_storyboard = true;
    }

    auto missions_it = j.find("missions");
    if (!loaded_storyboard) {
        if (missions_it == j.end() || !missions_it->is_array() || missions_it->empty()) {
            reason = std::string(EXTRA_MANIFEST_FILE) + " has empty or missing \"missions\" array";
            return false;
        }
    }

    std::unordered_set<std::string> seen_ids;
    for (const ExtraMissionEntry& existing : pack.missions)
        seen_ids.insert(existing.id);

    if (missions_it != j.end() && missions_it->is_array()) {
        for (const auto& mobj : *missions_it) {
            if (!mobj.is_object())
                continue;

            std::string entry_id;
            auto id_it = mobj.find("id");
            const bool has_id = (id_it != mobj.end() && parse_id_value(*id_it, entry_id));

            std::string norm_file_str;
            auto file_it = mobj.find("file");
            if (file_it != mobj.end() && file_it->is_string() && !file_it->get<std::string>().empty()) {
                char norm_file[512];
                if (EXTRA_MISSIONS_normalize_rel_path(file_it->get<std::string>().c_str(), norm_file, sizeof(norm_file)))
                    norm_file_str = norm_file;
            }

            // When loaded from a storyboard, matching entries by id or file override fields in-place.
            if (loaded_storyboard) {
                ExtraMissionEntry* target = nullptr;
                if (has_id) {
                    for (ExtraMissionEntry& existing : pack.missions) {
                        if (existing.id == entry_id) {
                            target = &existing;
                            break;
                        }
                    }
                }
                if (!target && !norm_file_str.empty()) {
                    for (ExtraMissionEntry& existing : pack.missions) {
                        if (ascii_iequal(existing.file, norm_file_str)) {
                            target = &existing;
                            break;
                        }
                    }
                }
                if (target) {
                    apply_mission_json_fields(mobj, *target, true);
                    continue;
                }
            }

            if (!has_id)
                continue;
            if (!seen_ids.insert(entry_id).second) {
                fprintf(stderr, "%spack '%s': duplicate mission id '%s', skipped\n",
                    EXTRA_LOG_PREFIX, pack.pack_id.c_str(), entry_id.c_str());
                continue;
            }
            if (file_it == mobj.end() || !file_it->is_string())
                continue;
            if (norm_file_str.empty()) {
                fprintf(stderr, "%spack '%s': mission '%s' has unsafe file path, skipped\n",
                    EXTRA_LOG_PREFIX, pack.pack_id.c_str(), entry_id.c_str());
                continue;
            }
            if (!has_ext_ci(norm_file_str, ".ucm")) {
                fprintf(stderr, "%spack '%s': mission '%s' file '%s' must end with '.ucm', skipped\n",
                    EXTRA_LOG_PREFIX, pack.pack_id.c_str(), entry_id.c_str(), norm_file_str.c_str());
                continue;
            }
            if (std::count(norm_file_str.begin(), norm_file_str.end(), '/') > 1) {
                fprintf(stderr, "%spack '%s': warning: mission '%s' file '%s' has nested subdirectories (engine voice lookup expects one slash)\n",
                    EXTRA_LOG_PREFIX, pack.pack_id.c_str(), entry_id.c_str(), norm_file_str.c_str());
            }

            ExtraMissionEntry entry;
            entry.id = std::move(entry_id);
            entry.file = std::move(norm_file_str);
            apply_mission_json_fields(mobj, entry, false);
            pack.missions.push_back(std::move(entry));
        }
    }

    if (pack.missions.empty()) {
        reason = std::string(EXTRA_MANIFEST_FILE) + " contains no valid mission entries";
        return false;
    }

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

    // Trim leading/trailing horizontal whitespace and copy converting '\' -> '/'.
    while (*in == ' ' || *in == '\t')
        in++;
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
    while (len > 0 && (tmp[len - 1] == ' ' || tmp[len - 1] == '\t'))
        len--;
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
        // Fallback Latin-1 accented letters to crisp ASCII for FONT2D.
        if (cp >= 0x00C0u && cp <= 0x00FFu) {
            static constexpr const char* kLatin1Ascii[64] = {
                "A", "A", "A", "A", "A", "A", "AE", "C",
                "E", "E", "E", "E", "I", "I", "I", "I",
                "D", "N", "O", "O", "O", "O", "O", "x",
                "O", "U", "U", "U", "U", "Y", "Th", "ss",
                "a", "a", "a", "a", "a", "a", "ae", "c",
                "e", "e", "e", "e", "i", "i", "i", "i",
                "d", "n", "o", "o", "o", "o", "o", "/",
                "o", "u", "u", "u", "u", "y", "th", "y",
            };
            out += kLatin1Ascii[cp - 0x00C0u];
            continue;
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

bool EXTRA_MISSIONS_current_pack_uses_map(void)
{
    if (!g_feature_flags.ext_extra_missions)
        return false;
    const ExtraMissionPack* pack = EXTRA_MISSIONS_current_pack();
    if (!pack || !pack->is_storyboard || pack->districts.empty() || pack->missions.empty())
        return false;
    // Use the overworld map only when every mission in the storyboard maps to
    // a valid district coordinate (so no mission can become unreachable).
    for (const ExtraMissionEntry& m : pack->missions) {
        bool found = false;
        for (const ExtraDistrict& d : pack->districts) {
            if (d.id == m.district_id) {
                found = true;
                break;
            }
        }
        if (!found)
            return false;
    }
    return true;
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

    // Force style.tma / instyle.tma / textype.txt / world & prim texture reload
    // even if the pack level shares the same world number as the previous level.
    TEXTURE_invalidate_world_cache();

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
    TEXTURE_invalidate_world_cache();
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
    TEXTURE_invalidate_world_cache();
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
    int target_cursor = -1;
    const bool just_completed = pack.save.completed.count(s_return_mission_id) > 0;
    if (just_completed) {
        // Prefer a newly unlocked (uncompleted) mission whose parent is the mission we just beat.
        for (size_t i = 0; i < unlocked.size(); i++) {
            const ExtraMissionEntry& m = pack.missions[unlocked[i]];
            if (EXTRA_MISSIONS_is_mission_completed(pack, m))
                continue;
            for (const std::string& pid : m.parents) {
                if (pid == s_return_mission_id) {
                    target_cursor = (int)i;
                    break;
                }
            }
            if (target_cursor >= 0)
                break;
        }
        // Otherwise pick the earliest remaining uncompleted unlocked mission.
        if (target_cursor < 0) {
            for (size_t i = 0; i < unlocked.size(); i++) {
                if (!EXTRA_MISSIONS_is_mission_completed(pack, pack.missions[unlocked[i]])) {
                    target_cursor = (int)i;
                    break;
                }
            }
        }
    }
    if (target_cursor < 0) {
        for (size_t i = 0; i < unlocked.size(); i++) {
            if (pack.missions[unlocked[i]].id == s_return_mission_id) {
                target_cursor = (int)i;
                break;
            }
        }
    }
    if (!unlocked.empty())
        s_selected_mission = (target_cursor >= 0) ? target_cursor : std::clamp(s_selected_mission, 0, (int)unlocked.size() - 1);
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
