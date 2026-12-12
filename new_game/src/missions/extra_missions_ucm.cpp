// Read-only, bounds-checked .ucm binary inspector & disk asset/voice probe.
// Matches the exact binary layout read by ELEV_load_name() / ELEV_load_level()
// (assets/formats/elev.cpp) and PLAYCUTS_Read() (missions/playcuts.cpp), plus
// optional .lgt lighting flag peeking (engine/graphics/lighting/night.cpp).

#define EXTRA_MISSIONS_INTERNAL
#include "missions/extra_missions.h"
#include "missions/extra_missions_ucm.h"

#include "engine/graphics/lighting/ed_light.h" // ED_Light
#include "engine/graphics/lighting/night.h" // NIGHT_Colour, NIGHT_FLAG_*
#include "engine/io/file.h" // FILE_resolve_ci, fopen_ci
#include "engine/io/user_data.h" // USERDATA_root
#include "localization/localization.h" // LOC_active_mod, LOC_media
#include "missions/eway_globals.h" // EWAY_SUBTYPE_ANIMAL_*
#include "missions/mission.h" // MAX_EVENTPOINTS, WPT_*, PT_*, ET_*, MISSION_FLAG_*
#include "missions/playcuts.h" // CPPacket

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;

namespace {

// Upper bound on .ucm file read into memory (typical files are 40-150 KB).
constexpr uint64_t UCM_MAX_FILE_BYTES = 4u * 1024u * 1024u;
// Exact on-disk EventPoint size: 14-byte header + 60-byte payload (elev.cpp:239-242).
constexpr size_t UCM_EVENTPOINT_HDR_BYTES = 14;
constexpr size_t UCM_EVENTPOINT_BODY_BYTES = 60;
constexpr size_t UCM_EVENTPOINT_BYTES = UCM_EVENTPOINT_HDR_BYTES + UCM_EVENTPOINT_BODY_BYTES;
// Fixed header before EventPoints: 2*SLONG + 5*_MAX_PATH + 4*UWORD = 1316 bytes.
constexpr size_t UCM_HEADER_BYTES = 4 + 4 + 5 * _MAX_PATH + 2 + 2 + 2 + 2;
constexpr size_t UCM_MIN_VALID_BYTES = UCM_HEADER_BYTES + MAX_EVENTPOINTS * UCM_EVENTPOINT_BYTES;
// Sanity caps for variable-length message / cutscene records.
constexpr SLONG UCM_MAX_MESSAGE_LEN = 4096;
constexpr int UCM_MAX_PREVIEW_MESSAGES = 3;
constexpr size_t UCM_MAX_PREVIEW_CHARS = 180;
constexpr SLONG LGT_MAX_LIGHTS_SANITY = 4096;
// Cutscene packet type for subtitle text (missions/playcuts.cpp).
constexpr UBYTE UCM_PLAYCUT_PT_TEXT = 5;
// On-disk CPChannel size (8 scalar bytes + 4-byte 32-bit pointer placeholder).
constexpr size_t UCM_CPCHANNEL_DISK_BYTES = 12;

struct BinReader {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;

    size_t remaining() const { return (pos <= size) ? (size - pos) : 0; }

    bool skip(size_t n)
    {
        if (n > remaining())
            return false;
        pos += n;
        return true;
    }

    bool read_bytes(void* dst, size_t n)
    {
        if (n > remaining())
            return false;
        if (n > 0)
            memcpy(dst, data + pos, n);
        pos += n;
        return true;
    }

    bool read_u8(UBYTE& out) { return read_bytes(&out, 1); }

    bool read_u16(UWORD& out)
    {
        uint8_t b[2];
        if (!read_bytes(b, 2))
            return false;
        out = (UWORD)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
        return true;
    }

    bool read_i32(SLONG& out)
    {
        uint8_t b[4];
        if (!read_bytes(b, 4))
            return false;
        const uint32_t v = (uint32_t)b[0]
            | ((uint32_t)b[1] << 8)
            | ((uint32_t)b[2] << 16)
            | ((uint32_t)b[3] << 24);
        out = (SLONG)v;
        return true;
    }

    bool read_u32(ULONG& out)
    {
        SLONG v = 0;
        if (!read_i32(v))
            return false;
        out = (ULONG)v;
        return true;
    }

    bool read_fixed_string(size_t field_bytes, std::string& out)
    {
        if (field_bytes > remaining())
            return false;
        const char* p = (const char*)(data + pos);
        size_t len = 0;
        while (len < field_bytes && p[len] != '\0')
            len++;
        out.assign(p, len);
        pos += field_bytes;
        return true;
    }
};

static fs::path path_from_utf8(const std::string& s)
{
    return fs::path(std::u8string((const char8_t*)s.data(), s.size()));
}

static std::string to_lower_ascii(std::string s)
{
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
    }
    return s;
}

static std::string sanitize_ucm_text(const char* raw, size_t max_len)
{
    std::string out;
    out.reserve(std::min(max_len, (size_t)UCM_MAX_PREVIEW_CHARS));
    bool prev_space = true;
    for (size_t i = 0; i < max_len && raw[i] != '\0'; i++) {
        const unsigned char c = (unsigned char)raw[i];
        if (c == '\r' || c == '\n' || c == '\t' || c == '|') {
            if (!prev_space && !out.empty()) {
                out.push_back(' ');
                prev_space = true;
            }
            continue;
        }
        if (c < 0x20 || c == 0x7F)
            continue;
        if (c == ' ') {
            if (prev_space)
                continue;
            prev_space = true;
        } else {
            prev_space = false;
        }
        out.push_back((char)c);
        if (out.size() >= UCM_MAX_PREVIEW_CHARS) {
            out += "...";
            break;
        }
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

static bool regular_file_exists_ci(const std::string& path, std::string* resolved_out = nullptr)
{
    if (path.empty())
        return false;
    char ci[512];
    FILE_resolve_ci(path.c_str(), ci, sizeof(ci));
    std::error_code ec;
    const fs::path fp = path_from_utf8(ci);
    if (!fs::is_regular_file(fp, ec))
        return false;
    if (resolved_out)
        *resolved_out = ci;
    return true;
}

// Resolves a relative asset against pack_dir first, then USERDATA_root, then working dir.
static bool resolve_asset_pure(const std::string& pack_dir_utf8, const std::string& raw_path, std::string& resolved_out)
{
    char norm[512];
    if (!EXTRA_MISSIONS_normalize_rel_path(raw_path.c_str(), norm, sizeof(norm)))
        return false;

    if (!pack_dir_utf8.empty()) {
        const std::string candidate = pack_dir_utf8 + "/" + norm;
        if (regular_file_exists_ci(candidate, &resolved_out))
            return true;
    }

    const char* user_root = USERDATA_root();
    if (user_root && user_root[0]) {
        const std::string candidate = std::string(user_root) + norm;
        if (regular_file_exists_ci(candidate, &resolved_out))
            return true;
    }

    if (regular_file_exists_ci(norm, &resolved_out))
        return true;

    return false;
}

static UcmAssetStatus probe_asset_status(
    const std::string& pack_dir_utf8,
    const std::string& header_path,
    std::string* resolved_out = nullptr)
{
    if (header_path.empty())
        return UcmAssetStatus::None;
    std::string resolved;
    if (resolve_asset_pure(pack_dir_utf8, header_path, resolved)) {
        if (resolved_out)
            *resolved_out = resolved;
        return UcmAssetStatus::Ok;
    }
    return UcmAssetStatus::Missing;
}

static bool read_whole_file(const std::string& path, uint64_t max_bytes, std::vector<uint8_t>& out, uint64_t& actual_size)
{
    out.clear();
    actual_size = 0;

    FILE* f = fopen_ci(path.c_str(), "rb");
    if (!f)
        return false;

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    const long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return false;
    }
    actual_size = (uint64_t)sz;
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return false;
    }

    const size_t to_read = (size_t)std::min<uint64_t>(actual_size, max_bytes);
    out.resize(to_read);
    if (to_read > 0) {
        const size_t got = fread(out.data(), 1, to_read, f);
        out.resize(got);
    }
    fclose(f);
    return true;
}

static void inspect_lgt_flags(const std::string& lgt_resolved_path, UcmMetadata& meta)
{
    std::vector<uint8_t> buf;
    uint64_t sz = 0;
    if (!read_whole_file(lgt_resolved_path, 512u * 1024u, buf, sz))
        return;

    BinReader r { buf.data(), buf.size(), 0 };
    SLONG sizeof_ed_light = 0;
    SLONG ed_max_lights = 0;
    SLONG sizeof_night_colour = 0;
    if (!r.read_i32(sizeof_ed_light) || !r.read_i32(ed_max_lights) || !r.read_i32(sizeof_night_colour))
        return;

    sizeof_ed_light &= 0xffff;
    if ((size_t)sizeof_ed_light != sizeof(ED_Light) || (size_t)sizeof_night_colour != sizeof(NIGHT_Colour))
        return;
    if (ed_max_lights < 0 || ed_max_lights > LGT_MAX_LIGHTS_SANITY)
        return;

    const size_t lights_bytes = (size_t)ed_max_lights * sizeof(ED_Light);
    // Skip light array + ed_light_free (SLONG).
    if (!r.skip(lights_bytes + 4))
        return;

    ULONG flag = 0;
    if (!r.read_u32(flag))
        return;

    meta.has_lgt_info = true;
    meta.is_daytime = (flag & NIGHT_FLAG_DAYTIME) != 0;
    meta.lamposts_on = (flag & NIGHT_FLAG_LIGHTS_UNDER_LAMPOSTS) != 0;
}

static bool skip_cutscene_safe(BinReader& r)
{
    UBYTE ver = 0;
    UBYTE channel_count = 0;
    if (!r.read_u8(ver) || !r.read_u8(channel_count))
        return false;
    (void)ver;

    for (UBYTE ch = 0; ch < channel_count; ch++) {
        UBYTE hdr[UCM_CPCHANNEL_DISK_BYTES];
        if (!r.read_bytes(hdr, sizeof(hdr)))
            return false;
        const UWORD packet_count = (UWORD)((uint16_t)hdr[6] | ((uint16_t)hdr[7] << 8));
        for (UWORD pk = 0; pk < packet_count; pk++) {
            CPPacket pkt {};
            if (!r.read_bytes(&pkt, sizeof(CPPacket)))
                return false;
            if (pkt.type == UCM_PLAYCUT_PT_TEXT && pkt.pos.X != 0) {
                SLONG text_len = 0;
                if (!r.read_i32(text_len))
                    return false;
                if (text_len < 0 || text_len > UCM_MAX_MESSAGE_LEN * 4)
                    return false;
                if (!r.skip((size_t)text_len))
                    return false;
            }
        }
    }
    return true;
}

static std::string extract_ucm_stem_lower(const std::string& rel_path)
{
    size_t slash = rel_path.find_last_of("/\\");
    std::string leaf = (slash == std::string::npos) ? rel_path : rel_path.substr(slash + 1);
    size_t dot = leaf.find_last_of('.');
    if (dot != std::string::npos)
        leaf.resize(dot);
    return to_lower_ascii(leaf);
}

static void scan_talk_dir_for_stem(
    const fs::path& dir,
    const std::string& prefix_lower,
    std::unordered_set<std::string>& seen_files)
{
    std::error_code ec;
    if (!fs::is_directory(dir, ec))
        return;

    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        if (!it->is_regular_file(ec2))
            continue;
        const std::u8string u8 = it->path().filename().u8string();
        std::string name((const char*)u8.data(), u8.size());
        std::string lower = to_lower_ascii(name);
        if (lower.size() > prefix_lower.size() + 4
            && lower.compare(0, prefix_lower.size(), prefix_lower) == 0
            && lower.compare(lower.size() - 4, 4, ".wav") == 0) {
            seen_files.insert(lower);
        }
    }
}

static int count_voice_wavs(const std::string& pack_dir_utf8, const std::string& ucm_rel_path)
{
    const std::string stem = extract_ucm_stem_lower(ucm_rel_path);
    if (stem.empty())
        return 0;

    const std::string prefix = stem + ".ucm";
    std::unordered_set<std::string> seen;

    if (!pack_dir_utf8.empty())
        scan_talk_dir_for_stem(path_from_utf8(pack_dir_utf8) / "talk2", prefix, seen);

    const char* user_root = USERDATA_root();
    if (user_root && user_root[0])
        scan_talk_dir_for_stem(path_from_utf8(user_root) / "talk2", prefix, seen);

    scan_talk_dir_for_stem(fs::path("talk2"), prefix, seen);

    const char* active_mod = LOC_active_mod();
    if (active_mod && active_mod[0]) {
        if (user_root && user_root[0]) {
            scan_talk_dir_for_stem(
                path_from_utf8(user_root) / "localizations" / path_from_utf8(active_mod) / "voice" / "talk2",
                prefix,
                seen);
        }
        scan_talk_dir_for_stem(
            fs::path("localizations") / path_from_utf8(active_mod) / "voice" / "talk2",
            prefix,
            seen);
    }

    return (int)seen.size();
}

static bool probe_briefing_voice(const std::string& pack_dir_utf8, const std::string& voice_rel_path)
{
    if (voice_rel_path.empty())
        return false;
    // Check localization media override first (matches PlayTalk precedence).
    const char* loc = LOC_media(voice_rel_path.c_str());
    if (loc && loc != voice_rel_path.c_str())
        return true;
    std::string resolved;
    return resolve_asset_pure(pack_dir_utf8, voice_rel_path, resolved);
}

static const char* player_type_name(SLONG pt)
{
    switch (pt) {
    case PT_ROPER:
        return "Roper";
    case PT_COP:
        return "Cop";
    case PT_GANG:
        return "Thug";
    case PT_DARCI:
    default:
        return "Darci";
    }
}

static bool enemy_is_hostile(SLONG et)
{
    switch (et) {
    case ET_GANG_RASTA:
    case ET_GANG_RED:
    case ET_GANG_GREY:
    case ET_GANG_RASTA_PISTOL:
    case ET_GANG_RED_SHOTGUN:
    case ET_GANG_GREY_AK47:
    case ET_WORKMAN_GRENADE:
    case ET_MIB1:
    case ET_MIB2:
    case ET_MIB3:
        return true;
    default:
        return false;
    }
}

static void add_unique_string(std::vector<std::string>& vec, const char* s)
{
    for (const std::string& item : vec) {
        if (item == s)
            return;
    }
    vec.emplace_back(s);
}

static UcmMetadata parse_ucm(
    const std::string& pack_dir_utf8,
    const std::string& ucm_rel_path,
    const std::string& briefing_voice_rel_path)
{
    UcmMetadata meta;
    meta.briefing_voice_specified = !briefing_voice_rel_path.empty();
    meta.briefing_voice_exists = probe_briefing_voice(pack_dir_utf8, briefing_voice_rel_path);
    meta.voice_wav_count = count_voice_wavs(pack_dir_utf8, ucm_rel_path);

    if (!resolve_asset_pure(pack_dir_utf8, ucm_rel_path, meta.resolved_path)) {
        meta.file_exists = false;
        meta.is_stub = true;
        meta.can_launch = false;
        return meta;
    }
    meta.file_exists = true;

    std::vector<uint8_t> buf;
    if (!read_whole_file(meta.resolved_path, UCM_MAX_FILE_BYTES, buf, meta.file_size)) {
        meta.file_exists = false;
        meta.is_stub = true;
        meta.can_launch = false;
        return meta;
    }

    BinReader r { buf.data(), buf.size(), 0 };

    // Read header fields safely (even for stubs, we extract whatever fits).
    UWORD map_index = 0;
    UWORD used_ep = 0;
    UWORD free_ep = 0;
    UBYTE crime_raw = 0;
    UBYTE fake_civs = 0;

    bool header_ok = r.read_i32(meta.version)
        && r.read_i32(meta.flags)
        && r.read_fixed_string(_MAX_PATH, meta.brief_name)
        && r.read_fixed_string(_MAX_PATH, meta.lightmap_name)
        && r.read_fixed_string(_MAX_PATH, meta.map_name)
        && r.read_fixed_string(_MAX_PATH, meta.mission_name)
        && r.read_fixed_string(_MAX_PATH, meta.citsez_name)
        && r.read_u16(map_index)
        && r.read_u16(used_ep)
        && r.read_u16(free_ep)
        && r.read_u8(crime_raw)
        && r.read_u8(fake_civs);
    (void)map_index;
    (void)used_ep;
    (void)free_ep;

    meta.crime_rate = (crime_raw == 0) ? 50 : crime_raw;
    meta.fake_civs = fake_civs;

    // Probe referenced assets on disk.
    std::string lgt_resolved;
    meta.lightmap_status = probe_asset_status(pack_dir_utf8, meta.lightmap_name, &lgt_resolved);
    meta.map_status = probe_asset_status(pack_dir_utf8, meta.map_name);
    meta.citsez_status = probe_asset_status(pack_dir_utf8, meta.citsez_name);

    if (meta.lightmap_status == UcmAssetStatus::Ok && !lgt_resolved.empty())
        inspect_lgt_flags(lgt_resolved, meta);

    // Stub / invalid version detection before walking EventPoints.
    if (!header_ok || meta.version <= 0 || meta.version > 100 || buf.size() < UCM_MIN_VALID_BYTES) {
        meta.is_stub = true;
        meta.missing_map = (meta.map_status != UcmAssetStatus::Ok);
        meta.can_launch = false;
        return meta;
    }

    // Parse MAX_EVENTPOINTS (512) records of 74 bytes each (14-byte header + 60-byte payload).
    int mess_count = 0;
    int cutscene_count = 0;

    for (int i = 0; i < MAX_EVENTPOINTS; i++) {
        UBYTE ep_hdr[UCM_EVENTPOINT_HDR_BYTES];
        SLONG ep_data[10];
        SLONG ep_radius = 0;
        SLONG ep_xyz[3];
        UWORD ep_next = 0;
        UWORD ep_prev = 0;

        if (!r.read_bytes(ep_hdr, sizeof(ep_hdr))) {
            meta.is_stub = true;
            break;
        }
        bool body_ok = true;
        for (int d = 0; d < 10 && body_ok; d++)
            body_ok = r.read_i32(ep_data[d]);
        body_ok = body_ok
            && r.read_i32(ep_radius)
            && r.read_i32(ep_xyz[0])
            && r.read_i32(ep_xyz[1])
            && r.read_i32(ep_xyz[2])
            && r.read_u16(ep_next)
            && r.read_u16(ep_prev);
        (void)ep_radius;
        (void)ep_xyz;
        (void)ep_next;
        (void)ep_prev;
        if (!body_ok) {
            meta.is_stub = true;
            break;
        }

        const UBYTE wpt_type = ep_hdr[2];
        const UBYTE used = ep_hdr[3];
        if (!used)
            continue;

        meta.used_waypoints++;

        switch (wpt_type) {
        case WPT_CREATE_PLAYER:
            meta.player_spawn_count++;
            add_unique_string(meta.player_types, player_type_name(ep_data[0]));
            break;
        case WPT_CREATE_ENEMIES: {
            const SLONG et = (meta.version >= 3) ? (ep_data[0] & 0xffff) : ep_data[0];
            if (enemy_is_hostile(et))
                meta.hostile_count++;
            else
                meta.friendly_civ_count++;
        } break;
        case WPT_CREATE_VEHICLE:
            meta.vehicle_count++;
            break;
        case WPT_CREATE_ITEM:
        case WPT_CREATE_TREASURE:
            meta.item_count++;
            break;
        case WPT_CREATE_CREATURE:
            meta.creature_count++;
            if (ep_data[0] == EWAY_SUBTYPE_ANIMAL_BALROG)
                meta.has_balrog = true;
            else if (ep_data[0] == EWAY_SUBTYPE_ANIMAL_BANE)
                meta.has_bane = true;
            else if (ep_data[0] == EWAY_SUBTYPE_ANIMAL_GARGOYLE)
                meta.has_gargoyle = true;
            else if (ep_data[0] == EWAY_SUBTYPE_ANIMAL_BAT)
                meta.has_bat = true;
            break;
        case WPT_CREATE_CAMERA:
            meta.camera_count++;
            break;
        case WPT_MESSAGE:
            mess_count++;
            break;
        case WPT_NAV_BEACON:
            mess_count++;
            break;
        case WPT_BONUS_POINTS:
            meta.bonus_count++;
            mess_count++;
            break;
        case WPT_CONVERSATION:
            meta.conversation_count++;
            mess_count++;
            break;
        case WPT_CUT_SCENE:
            cutscene_count++;
            break;
        case WPT_END_GAME_WIN:
            meta.has_win_trigger = true;
            break;
        case WPT_END_GAME_LOSE:
            meta.has_fail_trigger = true;
            break;
        default:
            break;
        }
    }

    meta.message_count = mess_count;
    meta.cutscene_count = cutscene_count;

    // Post-EventPoint scalars (elev.cpp:1426-1440).
    if (!meta.is_stub) {
        bool post_ok = true;
        if (meta.version > 5)
            post_ok = r.skip(254);

        UBYTE boredom = 4;
        if (post_ok && r.read_u8(boredom)) {
            if (meta.version < 10)
                boredom = 4;
            if (boredom < 4)
                boredom = 4;
            meta.boredom_rate = boredom;
        } else {
            post_ok = false;
        }

        if (post_ok && meta.version > 8) {
            UBYTE fake_cars = 0;
            UBYTE music_world = 1;
            if (r.read_u8(fake_cars) && r.read_u8(music_world)) {
                meta.has_v9_fields = true;
                meta.fake_cars = fake_cars;
                meta.music_world = (music_world < 1) ? 1 : music_world;
            } else {
                post_ok = false;
            }
        }

        // Messages & cutscenes preview (elev.cpp:1444-1482).
        if (post_ok) {
            if (meta.version < 8) {
                for (int i = 0; i < mess_count; i++) {
                    SLONG len = _MAX_PATH;
                    if (meta.version > 4) {
                        if (!r.read_i32(len))
                            break;
                    }
                    if (len < 0 || len > UCM_MAX_MESSAGE_LEN || (size_t)len > r.remaining())
                        break;
                    const char* raw = (const char*)(r.data + r.pos);
                    if (!r.skip((size_t)len))
                        break;
                    if ((int)meta.opening_messages.size() < UCM_MAX_PREVIEW_MESSAGES) {
                        std::string clean = sanitize_ucm_text(raw, (size_t)len);
                        if (!clean.empty())
                            meta.opening_messages.push_back(std::move(clean));
                    }
                }
            } else {
                const int total = mess_count + cutscene_count;
                for (int i = 0; i < total; i++) {
                    UBYTE what = 0;
                    if (!r.read_u8(what))
                        break;
                    if (what == 1) {
                        SLONG len = 0;
                        if (!r.read_i32(len))
                            break;
                        if (len < 0 || len > UCM_MAX_MESSAGE_LEN || (size_t)len > r.remaining())
                            break;
                        const char* raw = (const char*)(r.data + r.pos);
                        if (!r.skip((size_t)len))
                            break;
                        if ((int)meta.opening_messages.size() < UCM_MAX_PREVIEW_MESSAGES) {
                            std::string clean = sanitize_ucm_text(raw, (size_t)len);
                            if (!clean.empty())
                                meta.opening_messages.push_back(std::move(clean));
                        }
                    } else if (what == 2) {
                        if (!skip_cutscene_safe(r))
                            break;
                    } else {
                        // Unknown record tag in malformed file — stop reading safely.
                        break;
                    }
                }
            }
        }
    }

    // Derive health flags.
    meta.missing_map = (meta.map_status != UcmAssetStatus::Ok);
    meta.no_player_spawn = !meta.is_stub && (meta.player_spawn_count == 0);
    meta.is_multiplayer = !meta.is_stub && (meta.player_spawn_count >= 2);
    meta.no_win_condition = !meta.is_stub && !meta.has_win_trigger;
    meta.is_legacy_format = !meta.is_stub && (meta.version > 0 && meta.version < 5);
    meta.can_launch = meta.file_exists && !meta.is_stub && !meta.missing_map;

    return meta;
}

static std::unordered_map<std::string, UcmMetadata> s_ucm_cache;

} // namespace

const UcmMetadata& EXTRA_MISSIONS_inspect_ucm(
    const std::string& pack_dir_utf8,
    const std::string& ucm_rel_path,
    const std::string& briefing_voice_rel_path)
{
    std::string key;
    key.reserve(pack_dir_utf8.size() + ucm_rel_path.size() + briefing_voice_rel_path.size() + 4);
    key += pack_dir_utf8;
    key.push_back('\x1f');
    key += ucm_rel_path;
    key.push_back('\x1f');
    key += briefing_voice_rel_path;

    auto it = s_ucm_cache.find(key);
    if (it != s_ucm_cache.end())
        return it->second;

    auto [inserted, _] = s_ucm_cache.emplace(
        std::move(key),
        parse_ucm(pack_dir_utf8, ucm_rel_path, briefing_voice_rel_path));
    return inserted->second;
}

void EXTRA_MISSIONS_clear_ucm_cache(void)
{
    s_ucm_cache.clear();
}
