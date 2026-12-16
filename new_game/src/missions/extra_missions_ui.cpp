// Extra Missions & Custom Campaign Pack frontend UI:
//   - Main menu button insertion at index 3 (preserving Save Game at index 2)
//   - FE_EXTRA_PACKS: scrollable pack/campaign selector + bottom info panel
//   - FE_EXTRA_MISSIONS: scrollable unlocked mission list with badges
//   - FE_EXTRA_BRIEF: live .ucm metadata & scrollable briefing + voice playback

#define EXTRA_MISSIONS_INTERNAL
#include "missions/extra_missions.h"
#include "missions/extra_missions_ucm.h"

#include "feature_flags.h"
#include "assets/sound_id.h" // S_MENU_CLICK_START, S_MENU_CLICK_END
#include "assets/xlat_str.h" // XLAT_str_ptr, X_*_INCREASED
#include "engine/audio/mfx.h" // MFX_play_stereo, MFX_QUICK_play, MFX_QUICK_stop, MFX_REPLACE
#include "engine/graphics/graphics_engine/game_graphics_engine.h" // ge_is_ntsc
#include "engine/graphics/pipeline/draw2d.h" // DRAW2D_Tri
#include "engine/graphics/pipeline/poly.h" // POLY_frame_init, POLY_frame_draw, POLY_PAGE_FONT2D, POLY_PAGE_COLOUR_ALPHA
#include "engine/graphics/text/font2d.h" // FONT2D_DrawString, FONT2D_DrawStringCentred, FONT2D_DrawStringRightJustify, FONT2D_DrawStrikethrough
#include "engine/graphics/text/font2d_globals.h" // FONT2D_leftmost_x, FONT2D_rightmost_x
#include "engine/graphics/text/menufont.h" // MENUFONT_Dimensions
#include "engine/input/input_frame.h" // input_key_just_pressed
#include "engine/platform/sdl3_bridge.h" // sdl3_get_ticks
#include "game/action_map/act_menu.h" // ACT_MENU_*
#include "game/input_actions.h" // INPUT_MASK_*
#include "localization/localization.h" // LOC_own, LOC_own_menu
#include "missions/mission.h" // MISSION_FLAG_*
#include "ui/frontend/frontend.h" // FE_*, OT_BUTTON, BIG_FONT_SCALE, SMALL_FONT_SCALE, FRONTEND_draw_button, FRONTEND_init_xition, FRONTEND_kibble_flurry, FRONTEND_stop_xition
#include "ui/frontend/frontend_globals.h" // menu_data, menu_state, fade_state, fade_mode, fade_rgb, menu_mode_queued
#include "ui/hud/panel.h" // PANEL_draw_quad

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Layout & colour constants (640x480 virtual UI frame)
// ---------------------------------------------------------------------------

constexpr int EXTRA_MENU_DATA_ROWS = (int)(sizeof(menu_data) / sizeof(menu_data[0]));
constexpr int EXTRA_MAINMENU_INSERT_IDX = 3; // right after Save Game (index 2)
constexpr int EXTRA_MENU_CENTRE_X = 320;
constexpr size_t EXTRA_HEADER_TITLE_MAX = 26;

// Pack list (FE_EXTRA_PACKS)
constexpr int PACK_LIST_VISIBLE = 10;
constexpr int PACK_LIST_X1 = 24;
constexpr int PACK_LIST_X2 = 616;
constexpr int PACK_LIST_Y1 = 92;
constexpr int PACK_LIST_Y2 = 308;
constexpr int PACK_ROW_Y0 = 100;
constexpr int PACK_ROW_PITCH = 20;
constexpr int PACK_INFO_Y1 = 316;
constexpr int PACK_INFO_Y2 = 434;

// Mission list (FE_EXTRA_MISSIONS)
constexpr int MISSION_LIST_VISIBLE = 16;
constexpr int MISSION_LIST_X1 = 24;
constexpr int MISSION_LIST_X2 = 616;
constexpr int MISSION_LIST_Y1 = 108;
constexpr int MISSION_LIST_Y2 = 436;
constexpr int MISSION_ROW_Y0 = 114;
constexpr int MISSION_ROW_PITCH = 20;

// Briefing & metadata screen (FE_EXTRA_BRIEF)
constexpr int BRIEF_BOX_X1 = 20;
constexpr int BRIEF_BOX_X2 = 620;
constexpr int BRIEF_BOX_Y1 = 88;
constexpr int BRIEF_BOX_Y2 = 436;
constexpr int BRIEF_TEXT_X = 32;
constexpr int BRIEF_TEXT_Y0 = 96;
constexpr int BRIEF_LINE_PITCH = 18;
constexpr int BRIEF_VISIBLE_LINES = 18;
constexpr int BRIEF_WRAP_WIDTH = 568;
constexpr int BRIEF_PAGE_STEP = 10;

// Native storyboard briefing layout (matches vanilla FE_BRIEFING x=20..400, y=100)
constexpr int STORY_BRIEF_TEXT_X = 20;
constexpr int STORY_BRIEF_TEXT_Y0 = 100;
constexpr int STORY_BRIEF_WRAP_WIDTH = 380;
constexpr int STORY_BRIEF_VISIBLE_LINES = 19;

// Colours (0xRRGGBB for FONT2D)
constexpr ULONG COL_WHITE = 0xFFFFFFu;
constexpr ULONG COL_DIM = 0x99AABB;
constexpr ULONG COL_MUTED = 0x778899;
constexpr ULONG COL_HEADER = 0xFFE088;
constexpr ULONG COL_ACCENT = 0x77DDFF;
constexpr ULONG COL_DONE = 0x66FF88;
constexpr ULONG COL_WARN = 0xFFBB44;
constexpr ULONG COL_ERROR = 0xFF4444;
constexpr ULONG COL_BRIEF = 0xEAEAEA;
constexpr ULONG COL_NOTES = 0xCCDDAA;
constexpr ULONG COL_MSG = 0xBBC8DD;
constexpr ULONG COL_FOOTER = 0xDDDDDD;

struct StyledLine {
    std::string text;
    ULONG colour = COL_WHITE;
};

static char s_title_buf[128] = "";
static int s_pack_scroll = 0;
static int s_mission_scroll = 0;
static int s_brief_scroll = 0;
static std::vector<StyledLine> s_brief_lines;
static bool s_brief_is_storyboard = false;
static bool s_brief_can_launch = false;
static std::string s_brief_block_reason;
static uint64_t s_launch_error_until_ms = 0;

// ---------------------------------------------------------------------------
// Drawing & text-wrapping helpers
// ---------------------------------------------------------------------------

static SWORD current_text_fade(void)
{
    SLONG f = (64 - fade_state) << 2;
    if (f < 0)
        f = 0;
    if (f > 255)
        f = 255;
    return (SWORD)f;
}

static ULONG scale_panel_alpha(ULONG base_argb)
{
    const ULONG base_a = (base_argb >> 24) & 0xFFu;
    const SLONG clamped = std::clamp<SLONG>(fade_state, 0, 63);
    const ULONG a = (base_a * (ULONG)clamped) / 63u;
    return (a << 24) | (base_argb & 0x00FFFFFFu);
}

static void draw_panel(float x1, float y1, float x2, float y2, ULONG argb)
{
    PANEL_draw_quad(x1, y1, x2, y2, POLY_PAGE_COLOUR_ALPHA, scale_panel_alpha(argb));
}

static void draw_shadow_text(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade)
{
    if (!text || !text[0])
        return;
    CBYTE* s = const_cast<CBYTE*>(text);
    FONT2D_DrawString(s, x + 2, y + 2, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
    FONT2D_DrawString(s, x, y, rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
}

static void draw_shadow_centred(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade)
{
    if (!text || !text[0])
        return;
    CBYTE* s = const_cast<CBYTE*>(text);
    FONT2D_DrawStringCentred(s, x + 2, y + 2, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
    FONT2D_DrawStringCentred(s, x, y, rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
}

static void draw_shadow_right(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade)
{
    if (!text || !text[0])
        return;
    CBYTE* s = const_cast<CBYTE*>(text);
    FONT2D_DrawStringRightJustifyNoWrap(s, x + 2, y + 2, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
    FONT2D_DrawStringRightJustifyNoWrap(s, x, y, rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
}

static SLONG measure_text_px(const std::string& s)
{
    SLONG w = 0;
    for (char c : s)
        w += FONT2D_GetLetterWidth((CBYTE)c);
    return w;
}

static std::string truncate_to_px(const std::string& s, SLONG max_px)
{
    if (max_px <= 0)
        return "";
    SLONG w = 0;
    size_t i = 0;
    for (; i < s.size(); i++) {
        const SLONG cw = FONT2D_GetLetterWidth((CBYTE)s[i]);
        if (w + cw > max_px)
            break;
        w += cw;
    }
    if (i == s.size())
        return s;

    const SLONG ell_w = FONT2D_GetLetterWidth('.') * 3;
    while (i > 0 && w + ell_w > max_px) {
        i--;
        w -= FONT2D_GetLetterWidth((CBYTE)s[i]);
    }
    return s.substr(0, i) + "...";
}

// Wraps `text` (honoring '\n', '\r', and '@') into lines of width <= max_px.
static void append_wrapped_lines(
    std::vector<StyledLine>& out,
    const std::string& text,
    SLONG max_px,
    ULONG colour)
{
    size_t pos = 0;
    while (pos <= text.size()) {
        // Extract one paragraph up to '\n', '\r', or '@'.
        size_t end = pos;
        while (end < text.size() && text[end] != '\n' && text[end] != '\r' && text[end] != '@')
            end++;

        const std::string para = text.substr(pos, end - pos);
        if (end < text.size()) {
            if (text[end] == '\r' && end + 1 < text.size() && text[end + 1] == '\n')
                pos = end + 2;
            else
                pos = end + 1;
        } else {
            pos = text.size() + 1;
        }

        if (para.empty()) {
            out.push_back({ "", colour });
            continue;
        }

        std::string cur;
        SLONG cur_w = 0;
        const SLONG space_w = FONT2D_GetLetterWidth(' ');

        size_t p = 0;
        while (p < para.size()) {
            while (p < para.size() && (para[p] == ' ' || para[p] == '\t'))
                p++;
            if (p >= para.size())
                break;

            size_t wend = p;
            while (wend < para.size() && para[wend] != ' ' && para[wend] != '\t')
                wend++;

            std::string word = para.substr(p, wend - p);
            p = wend;

            SLONG word_w = measure_text_px(word);

            // Hard-break an overlong single token (e.g. long file path) if needed.
            if (word_w > max_px) {
                if (!cur.empty()) {
                    out.push_back({ cur, colour });
                    cur.clear();
                    cur_w = 0;
                }
                size_t wi = 0;
                while (wi < word.size()) {
                    std::string chunk;
                    SLONG cw = 0;
                    while (wi < word.size()) {
                        const SLONG lw = FONT2D_GetLetterWidth((CBYTE)word[wi]);
                        if (!chunk.empty() && cw + lw > max_px)
                            break;
                        chunk.push_back(word[wi++]);
                        cw += lw;
                    }
                    out.push_back({ chunk, colour });
                }
                continue;
            }

            if (cur.empty()) {
                cur = std::move(word);
                cur_w = word_w;
            } else if (cur_w + space_w + word_w <= max_px) {
                cur.push_back(' ');
                cur += word;
                cur_w += space_w + word_w;
            } else {
                out.push_back({ cur, colour });
                cur = std::move(word);
                cur_w = word_w;
            }
        }
        if (!cur.empty())
            out.push_back({ cur, colour });
    }
}

static void set_header_title(const std::string& title)
{
    std::string trimmed = title;
    if (trimmed.size() > EXTRA_HEADER_TITLE_MAX) {
        trimmed.resize(EXTRA_HEADER_TITLE_MAX - 2);
        trimmed += "..";
    }
    snprintf(s_title_buf, sizeof(s_title_buf), "%s", trimmed.c_str());
    menu_state.title = s_title_buf;
}

static const char* asset_status_tag(UcmAssetStatus st)
{
    switch (st) {
    case UcmAssetStatus::Ok:
        return "[OK]";
    case UcmAssetStatus::Missing:
        return "[MISSING]";
    case UcmAssetStatus::None:
    default:
        return "[NONE]";
    }
}

static std::string leaf_name(const std::string& p)
{
    size_t slash = p.find_last_of("/\\");
    return (slash == std::string::npos) ? p : p.substr(slash + 1);
}

static std::string file_stem_local(const std::string& p)
{
    std::string l = leaf_name(p);
    size_t dot = l.find_last_of('.');
    if (dot != std::string::npos)
        l.resize(dot);
    return l;
}

static bool ascii_iequal_local(const std::string& a, const std::string& b)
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

static void clamp_pack_scroll(int total)
{
    const int sel = EXTRA_MISSIONS_selected_pack_index();
    if (sel < s_pack_scroll)
        s_pack_scroll = sel;
    if (sel >= s_pack_scroll + PACK_LIST_VISIBLE)
        s_pack_scroll = sel - PACK_LIST_VISIBLE + 1;
    const int max_scroll = std::max(0, total - PACK_LIST_VISIBLE);
    s_pack_scroll = std::clamp(s_pack_scroll, 0, max_scroll);
}

static void clamp_mission_scroll(int total)
{
    const int sel = EXTRA_MISSIONS_selected_mission_cursor();
    if (sel < s_mission_scroll)
        s_mission_scroll = sel;
    if (sel >= s_mission_scroll + MISSION_LIST_VISIBLE)
        s_mission_scroll = sel - MISSION_LIST_VISIBLE + 1;
    const int max_scroll = std::max(0, total - MISSION_LIST_VISIBLE);
    s_mission_scroll = std::clamp(s_mission_scroll, 0, max_scroll);
}

// ---------------------------------------------------------------------------
// Build briefing & metadata lines for FE_EXTRA_BRIEF
// ---------------------------------------------------------------------------

static void build_briefing_lines(const ExtraMissionPack& pack, const ExtraMissionEntry& mission, const UcmMetadata& meta)
{
    s_brief_lines.clear();
    s_brief_scroll = 0;
    s_brief_is_storyboard = pack.is_storyboard;
    s_brief_can_launch = meta.can_launch;
    s_brief_block_reason.clear();

    if (!meta.file_exists)
        s_brief_block_reason = LOC_own("CANNOT LAUNCH: MISSION FILE NOT FOUND");
    else if (meta.is_stub)
        s_brief_block_reason = LOC_own("CANNOT LAUNCH: INVALID STUB");
    else if (meta.missing_map)
        s_brief_block_reason = LOC_own("CANNOT LAUNCH: MISSING MAP");

    // Storyboard (.sty) campaigns display pure campaign briefings matching the
    // vanilla briefing screen (no metadata panel, no extra technical clutter).
    if (pack.is_storyboard) {
        if (!mission.briefing.empty())
            append_wrapped_lines(s_brief_lines, mission.briefing, STORY_BRIEF_WRAP_WIDTH, COL_WHITE);
        return;
    }

    char buf[256];

    // 1. Critical blocking status banners.
    if (!meta.file_exists) {
        s_brief_lines.push_back({ "[ERROR] " + s_brief_block_reason, COL_ERROR });
    } else if (meta.is_stub) {
        snprintf(buf, sizeof(buf), "[ERROR] STUB / TOO SMALL (v%d, %llu bytes)",
            (int)meta.version, (unsigned long long)meta.file_size);
        s_brief_lines.push_back({ buf, COL_ERROR });
    } else if (meta.missing_map) {
        snprintf(buf, sizeof(buf), "[ERROR] MISSING MAP (.iam): %s",
            meta.map_name.empty() ? "(none)" : meta.map_name.c_str());
        s_brief_lines.push_back({ buf, COL_ERROR });
    }

    // 2. Non-blocking health warnings.
    if (!meta.is_stub && meta.file_exists) {
        std::string warns;
        auto add_warn = [&](const char* w) {
            if (!warns.empty())
                warns += "  |  ";
            warns += w;
        };
        if (meta.no_player_spawn)
            add_warn("NO PLAYER SPAWN");
        if (meta.is_multiplayer) {
            snprintf(buf, sizeof(buf), "MULTIPLAYER (%d spawns)", meta.player_spawn_count);
            add_warn(buf);
        }
        if (meta.no_win_condition)
            add_warn("NO WIN CONDITION");
        if (meta.is_legacy_format) {
            snprintf(buf, sizeof(buf), "LEGACY FORMAT (v%d)", (int)meta.version);
            add_warn(buf);
        }
        if (!warns.empty())
            append_wrapped_lines(s_brief_lines, "[WARN] " + warns, BRIEF_WRAP_WIDTH, COL_WARN);
    }

    // 3. Mission title + category/author header line.
    {
        std::string head = mission.title;
        if (!mission.category.empty())
            head += "  [" + mission.category + "]";
        if (pack.save_progress && EXTRA_MISSIONS_is_mission_completed(pack, mission))
            head += "  [DONE]";
        append_wrapped_lines(s_brief_lines, head, BRIEF_WRAP_WIDTH, COL_HEADER);
    }

    // Protagonist string helper.
    std::string players_str;
    if (meta.player_types.empty()) {
        players_str = "None";
    } else {
        for (size_t i = 0; i < meta.player_types.size(); i++) {
            if (i > 0)
                players_str += "/";
            players_str += meta.player_types[i];
        }
    }

    // Bosses / creatures summary.
    std::string specials_str;
    auto add_special = [&](const char* name) {
        if (!specials_str.empty())
            specials_str += ", ";
        specials_str += name;
    };
    if (meta.has_balrog)
        add_special("Balrog");
    if (meta.has_bane)
        add_special("Bane");
    if (meta.has_gargoyle)
        add_special("Gargoyle");
    if (meta.has_bat)
        add_special("Bat");

    const std::string lgt_time = meta.has_lgt_info
        ? (meta.is_daytime ? " (Day)" : " (Night)")
        : "";

    if (!mission.briefing.empty()) {
        // Compact metadata block above briefing text (Spec §4.4).
        snprintf(buf, sizeof(buf), "File: %s  (v%d, %llu KB)",
            mission.file.c_str(), (int)meta.version,
            (unsigned long long)((meta.file_size + 512u) / 1024u));
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_DIM);

        snprintf(buf, sizeof(buf), "Map: %s %s   Light: %s %s%s",
            meta.map_name.empty() ? "-" : leaf_name(meta.map_name).c_str(),
            asset_status_tag(meta.map_status),
            meta.lightmap_name.empty() ? "-" : leaf_name(meta.lightmap_name).c_str(),
            asset_status_tag(meta.lightmap_status),
            lgt_time.c_str());
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_DIM);

        snprintf(buf, sizeof(buf), "Player: %s   Hostiles: %d   Civ/Ally: %d   Vehicles: %d",
            players_str.c_str(), meta.hostile_count, meta.friendly_civ_count, meta.vehicle_count);
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_DIM);

        snprintf(buf, sizeof(buf), "Win: %s  Fail: %s  Msgs: %d  Cuts: %d  Voice: %d wav%s%s",
            meta.has_win_trigger ? "Yes" : "No",
            meta.has_fail_trigger ? "Yes" : "No",
            meta.message_count,
            meta.cutscene_count,
            meta.voice_wav_count,
            specials_str.empty() ? "" : "  Boss: ",
            specials_str.c_str());
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_ACCENT);

        s_brief_lines.push_back({ "------------------------------------------------------------", COL_MUTED });

        // Briefing text.
        append_wrapped_lines(s_brief_lines, mission.briefing, BRIEF_WRAP_WIDTH, COL_BRIEF);

        if (!mission.notes.empty()) {
            s_brief_lines.push_back({ "", COL_WHITE });
            append_wrapped_lines(s_brief_lines, "Notes: " + mission.notes, BRIEF_WRAP_WIDTH, COL_NOTES);
        }
    } else {
        // Full metadata block when no briefing is present (Spec §4.4 & §5).
        snprintf(buf, sizeof(buf), "File: %s   Format: v%d   Size: %llu bytes",
            mission.file.c_str(), (int)meta.version, (unsigned long long)meta.file_size);
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_WHITE);

        if (!meta.mission_name.empty())
            append_wrapped_lines(s_brief_lines, "Internal Name: " + meta.mission_name, BRIEF_WRAP_WIDTH, COL_DIM);

        snprintf(buf, sizeof(buf), "Map (.iam): %s %s",
            meta.map_name.empty() ? "(none)" : meta.map_name.c_str(),
            asset_status_tag(meta.map_status));
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH,
            (meta.map_status == UcmAssetStatus::Ok) ? COL_DIM : COL_ERROR);

        snprintf(buf, sizeof(buf), "Light (.lgt): %s %s%s",
            meta.lightmap_name.empty() ? "(none)" : meta.lightmap_name.c_str(),
            asset_status_tag(meta.lightmap_status),
            lgt_time.c_str());
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_DIM);

        snprintf(buf, sizeof(buf), "CitSez (.txt): %s %s",
            meta.citsez_name.empty() ? "(none)" : meta.citsez_name.c_str(),
            asset_status_tag(meta.citsez_status));
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_DIM);

        if (!meta.is_stub) {
            std::string flag_str;
            if (meta.flags & MISSION_FLAG_SHOW_CRIMERATE)
                flag_str += " ShowCrime";
            if (meta.flags & MISSION_FLAG_CARS_WITH_ROAD_PRIMS)
                flag_str += " RoadPrims";

            if (meta.has_v9_fields) {
                snprintf(buf, sizeof(buf), "Crime: %u  FakeCivs: %u  FakeCars: %u  MusicWorld: %u%s",
                    (unsigned)meta.crime_rate, (unsigned)meta.fake_civs,
                    (unsigned)meta.fake_cars, (unsigned)meta.music_world, flag_str.c_str());
            } else {
                snprintf(buf, sizeof(buf), "Crime: %u  FakeCivs: %u  Boredom: %u%s",
                    (unsigned)meta.crime_rate, (unsigned)meta.fake_civs,
                    (unsigned)meta.boredom_rate, flag_str.c_str());
            }
            append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_DIM);

            snprintf(buf, sizeof(buf), "Waypoints: %d / %d   Player: %s (%d)",
                meta.used_waypoints, MAX_EVENTPOINTS, players_str.c_str(), meta.player_spawn_count);
            append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_WHITE);

            snprintf(buf, sizeof(buf), "NPCs: %d hostile, %d civ/ally   Vehicles: %d   Items: %d",
                meta.hostile_count, meta.friendly_civ_count, meta.vehicle_count, meta.item_count);
            append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_WHITE);

            snprintf(buf, sizeof(buf), "Triggers: Win=%s  Fail=%s  Msgs=%d  Conv=%d  Cams=%d  Cuts=%d",
                meta.has_win_trigger ? "Yes" : "No",
                meta.has_fail_trigger ? "Yes" : "No",
                meta.message_count, meta.conversation_count, meta.camera_count, meta.cutscene_count);
            append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_ACCENT);

            if (!specials_str.empty())
                append_wrapped_lines(s_brief_lines, "Creatures/Bosses: " + specials_str, BRIEF_WRAP_WIDTH, COL_WARN);
        }

        snprintf(buf, sizeof(buf), "Audio: %d voice WAV(s)%s",
            meta.voice_wav_count,
            meta.briefing_voice_specified
                ? (meta.briefing_voice_exists ? "   Briefing voice: [OK]" : "   Briefing voice: [MISSING]")
                : "");
        append_wrapped_lines(s_brief_lines, buf, BRIEF_WRAP_WIDTH, COL_ACCENT);

        if (!mission.notes.empty()) {
            s_brief_lines.push_back({ "------------------------------------------------------------", COL_MUTED });
            append_wrapped_lines(s_brief_lines, "Notes: " + mission.notes, BRIEF_WRAP_WIDTH, COL_NOTES);
        }

        if (!meta.opening_messages.empty()) {
            s_brief_lines.push_back({ "------------------------------------------------------------", COL_MUTED });
            s_brief_lines.push_back({ "In-level messages preview:", COL_HEADER });
            for (size_t i = 0; i < meta.opening_messages.size(); i++) {
                snprintf(buf, sizeof(buf), "%u) ", (unsigned)(i + 1));
                append_wrapped_lines(s_brief_lines, std::string(buf) + meta.opening_messages[i], BRIEF_WRAP_WIDTH, COL_MSG);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Screen renderers
// ---------------------------------------------------------------------------

static void draw_scroll_arrows(bool can_up, bool can_down, SLONG up_y, SLONG down_y)
{
    if (can_up)
        DRAW2D_Tri(320, up_y, 330, up_y + 10, 310, up_y + 10, fade_rgb, 0);
    if (can_down)
        DRAW2D_Tri(320, down_y + 10, 330, down_y, 310, down_y, fade_rgb, 0);
}

static void render_packs_screen(void)
{
    const SWORD fade = current_text_fade();
    const std::vector<ExtraMissionPack>& packs = EXTRA_MISSIONS_get_packs();

    if (packs.empty()) {
        draw_panel(40.0f, 140.0f, 600.0f, 320.0f, 0xB80A1018u);
        POLY_frame_draw(UC_FALSE, UC_FALSE);
        POLY_frame_init(UC_FALSE, UC_FALSE);

        draw_shadow_centred(LOC_own("No mission packs found in mission/"), 320, 200, COL_HEADER, fade);
        draw_shadow_centred(LOC_own("Place packs in mission/<pack_id>/pack.json"), 320, 232, COL_DIM, fade);
        draw_shadow_centred(LOC_own("ESC: BACK"), 320, 448, COL_FOOTER, fade);
        return;
    }

    const int total = (int)packs.size();
    clamp_pack_scroll(total);
    const int sel = EXTRA_MISSIONS_selected_pack_index();
    const int visible = std::min(total - s_pack_scroll, PACK_LIST_VISIBLE);

    // Pass 1: translucent backdrop panels & selection highlight.
    draw_panel((float)PACK_LIST_X1, (float)PACK_LIST_Y1, (float)PACK_LIST_X2, (float)PACK_LIST_Y2, 0xB80A1018u);
    draw_panel((float)PACK_LIST_X1, (float)PACK_INFO_Y1, (float)PACK_LIST_X2, (float)PACK_INFO_Y2, 0xB80A1018u);
    if (sel >= s_pack_scroll && sel < s_pack_scroll + visible) {
        const float hy = (float)(PACK_ROW_Y0 + (sel - s_pack_scroll) * PACK_ROW_PITCH);
        draw_panel((float)(PACK_LIST_X1 + 4), hy - 2.0f, (float)(PACK_LIST_X2 - 4), hy + 16.0f, 0x902C4B68u);
    }
    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);

    // Pass 2: text.
    char counter[48];
    snprintf(counter, sizeof(counter), "%d / %d", sel + 1, total);
    draw_shadow_right(counter, PACK_LIST_X2 - 8, PACK_LIST_Y1 - 18, COL_DIM, fade);

    for (int i = 0; i < visible; i++) {
        const int idx = s_pack_scroll + i;
        const ExtraMissionPack& p = packs[(size_t)idx];
        const SLONG y = PACK_ROW_Y0 + i * PACK_ROW_PITCH;
        const bool is_sel = (idx == sel);

        char count_buf[48];
        if (p.save_progress) {
            int done_count = 0;
            for (const ExtraMissionEntry& m : p.missions) {
                if (EXTRA_MISSIONS_is_mission_completed(p, m))
                    done_count++;
            }
            snprintf(count_buf, sizeof(count_buf), "(%d/%d)", done_count, (int)p.missions.size());
        } else {
            snprintf(count_buf, sizeof(count_buf), "(%d)", (int)p.missions.size());
        }

        const SLONG right_w = measure_text_px(count_buf) + 16;
        const std::string title_fit = truncate_to_px(p.title, (PACK_LIST_X2 - PACK_LIST_X1 - 24) - right_w);
        draw_shadow_text(title_fit.c_str(), PACK_LIST_X1 + 12, y, is_sel ? COL_WHITE : COL_DIM, fade);
        draw_shadow_right(count_buf, PACK_LIST_X2 - 12, y, is_sel ? COL_ACCENT : COL_MUTED, fade);
    }

    draw_scroll_arrows(s_pack_scroll > 0, s_pack_scroll + PACK_LIST_VISIBLE < total, PACK_LIST_Y1 - 12, PACK_LIST_Y2 + 2);

    // Bottom info panel for the selected pack.
    const ExtraMissionPack& cur = packs[(size_t)sel];
    SLONG info_y = PACK_INFO_Y1 + 8;

    std::string meta_line;
    if (!cur.author.empty())
        meta_line = "Author: " + cur.author + "   ";
    meta_line += "Folder: mission/" + cur.pack_id + "/";
    if (cur.user_folder)
        meta_line += " (User)";
    draw_shadow_text(truncate_to_px(meta_line, 568).c_str(), PACK_LIST_X1 + 12, info_y, COL_HEADER, fade);
    info_y += 20;

    std::string mode_line = cur.save_progress ? "Progress: Saved" : "Progress: Standalone (All Unlocked)";
    if (cur.save_progress && cur.carry_stats)
        mode_line += "   |   Stats: Carried";
    draw_shadow_text(mode_line.c_str(), PACK_LIST_X1 + 12, info_y, COL_ACCENT, fade);
    info_y += 22;

    if (!cur.description.empty()) {
        std::vector<StyledLine> desc_lines;
        append_wrapped_lines(desc_lines, cur.description, 568, COL_BRIEF);
        const size_t max_lines = std::min<size_t>(desc_lines.size(), 3);
        for (size_t i = 0; i < max_lines; i++) {
            draw_shadow_text(desc_lines[i].text.c_str(), PACK_LIST_X1 + 12, info_y + (SLONG)i * 18, COL_BRIEF, fade);
        }
    }

    draw_shadow_centred(LOC_own("ENTER: OPEN PACK   ESC: BACK"), 320, 448, COL_FOOTER, fade);
}

// Active districts on the overworld map (sorted by screen X, matching FRONTEND_districts).
struct MapDistrictView {
    size_t district_idx = 0;
    std::vector<int> unlocked_cursors; // indices into EXTRA_MISSIONS_unlocked_indices(*pack)
    bool has_uncompleted = false;
};

static std::vector<MapDistrictView> build_map_districts(
    const ExtraMissionPack& pack,
    const std::vector<size_t>& unlocked)
{
    std::vector<MapDistrictView> views;
    views.reserve(pack.districts.size());

    for (size_t di = 0; di < pack.districts.size(); di++) {
        const int did = pack.districts[di].id;
        MapDistrictView view;
        view.district_idx = di;
        for (size_t u = 0; u < unlocked.size(); u++) {
            const ExtraMissionEntry& m = pack.missions[unlocked[u]];
            if (m.district_id == did) {
                view.unlocked_cursors.push_back((int)u);
                if (!EXTRA_MISSIONS_is_mission_completed(pack, m))
                    view.has_uncompleted = true;
            }
        }
        if (!view.unlocked_cursors.empty())
            views.push_back(std::move(view));
    }
    return views;
}

static void find_map_selection(
    const std::vector<MapDistrictView>& views,
    int unlocked_cursor,
    int& out_view_idx,
    int& out_local_idx)
{
    out_view_idx = 0;
    out_local_idx = 0;
    for (size_t vi = 0; vi < views.size(); vi++) {
        for (size_t li = 0; li < views[vi].unlocked_cursors.size(); li++) {
            if (views[vi].unlocked_cursors[li] == unlocked_cursor) {
                out_view_idx = (int)vi;
                out_local_idx = (int)li;
                return;
            }
        }
    }
}

static void render_missions_map_screen(const ExtraMissionPack& pack, const std::vector<size_t>& unlocked)
{
    // Match vanilla FE_MAPSCREEN: only draw district dots/labels once the map
    // wipe reaches full opacity (fade_state == 63) or while fading out (fade_mode == 2).
    if (fade_mode != 2 && fade_state != 63)
        return;

    const std::vector<MapDistrictView> views = build_map_districts(pack, unlocked);
    if (views.empty())
        return;

    const SWORD fade = current_text_fade();

    // Bottom stats bar (CON / STA / STR / REF), matching FRONTEND_draw_districts().
    {
        const ExtraMissionStats& st = (pack.save_progress && pack.carry_stats)
            ? pack.save.darci
            : pack.starting_stats;
        CBYTE str2[200];
        snprintf(str2, sizeof(str2), "%s: %03d  %s: %03d  %s: %03d  %s: %03d",
            XLAT_str_ptr(X_CON_INCREASED), (int)st.constitution,
            XLAT_str_ptr(X_STA_INCREASED), (int)st.stamina,
            XLAT_str_ptr(X_STR_INCREASED), (int)st.strength,
            XLAT_str_ptr(X_REF_INCREASED), (int)st.skill);
        const SLONG y_pos = ge_is_ntsc() ? 434 : 454;
        FONT2D_DrawStringCentred(str2, 320 + 2, y_pos + 2, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
        FONT2D_DrawStringCentred(str2, 320, y_pos, 0xffffff, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
    }

    int sel_view = 0;
    int sel_local = 0;
    find_map_selection(views, EXTRA_MISSIONS_selected_mission_cursor(), sel_view, sel_local);

    // Flash the district containing the earliest uncompleted mission in storyboard order.
    int flash_view = -1;
    int best_mission_order = (int)pack.missions.size() + 1;
    for (size_t vi = 0; vi < views.size(); vi++) {
        for (int ucur : views[vi].unlocked_cursors) {
            const size_t midx = unlocked[(size_t)ucur];
            if (!EXTRA_MISSIONS_is_mission_completed(pack, pack.missions[midx])
                && (int)midx < best_mission_order) {
                best_mission_order = (int)midx;
                flash_view = (int)vi;
            }
        }
    }

    for (size_t vi = 0; vi < views.size(); vi++) {
        const MapDistrictView& v = views[vi];
        const ExtraDistrict& d = pack.districts[v.district_idx];
        const bool is_sel = ((int)vi == sel_view);
        const UBYTE is_flash = ((int)vi == flash_view) ? UC_TRUE : UC_FALSE;

        if (v.has_uncompleted) {
            FRONTEND_draw_button(d.x, d.y, is_sel ? 5 : 6, is_flash);
        } else {
            FRONTEND_draw_button(d.x, d.y, (UBYTE)(is_sel ? 1 : 0) | 4, is_flash);
        }

        if (is_sel) {
            const SLONG x = d.x;
            SLONG y = d.y;
            const int count = (int)v.unlocked_cursors.size();
            if (count > 1 && y + (count - 1) * 20 > 410)
                y = std::max<SLONG>(80, 410 - (count - 1) * 20);

            for (int j = 0; j < count; j++) {
                const ExtraMissionEntry& m = pack.missions[unlocked[(size_t)v.unlocked_cursors[(size_t)j]]];
                const bool done = pack.save_progress && EXTRA_MISSIONS_is_mission_completed(pack, m);
                const ULONG rgb = (j == sel_local) ? 0xffffffu : 0x667788u;
                CBYTE* title = const_cast<CBYTE*>(m.title.c_str());

                if (x > 320) {
                    FONT2D_DrawStringRightJustify(title, x + 18 + 2, y + 2, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
                    FONT2D_DrawStringRightJustify(title, x + 18, y, rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
                    if (done) {
                        FONT2D_DrawStrikethrough(FONT2D_leftmost_x + 2 - 5, x + 2 + 25, y + 2, 0x000000, 256, POLY_PAGE_FONT2D, fade, UC_FALSE);
                        FONT2D_DrawStrikethrough(FONT2D_leftmost_x - 5, x + 25, y, rgb, 256, POLY_PAGE_FONT2D, fade, UC_TRUE);
                    }
                } else {
                    FONT2D_DrawString(title, x + 32 + 2, y + 2, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
                    FONT2D_DrawString(title, x + 32, y, rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
                    if (done) {
                        FONT2D_DrawStrikethrough(x + 2 + 15, FONT2D_rightmost_x + 2 + 30, y + 2, 0x000000, 256, POLY_PAGE_FONT2D, fade, UC_FALSE);
                        FONT2D_DrawStrikethrough(x + 15, FONT2D_rightmost_x + 30, y, rgb, 256, POLY_PAGE_FONT2D, fade, UC_TRUE);
                    }
                }
                y += 20;
            }
        }
    }
}

static void render_missions_screen(void)
{
    const SWORD fade = current_text_fade();
    const ExtraMissionPack* pack = EXTRA_MISSIONS_current_pack();
    if (!pack) {
        draw_shadow_centred(LOC_own("No pack selected"), 320, 220, COL_ERROR, fade);
        return;
    }

    const std::vector<size_t> unlocked = EXTRA_MISSIONS_unlocked_indices(*pack);
    const int total = (int)unlocked.size();

    if (EXTRA_MISSIONS_current_pack_uses_map() && total > 0) {
        render_missions_map_screen(*pack, unlocked);
        return;
    }

    if (total == 0) {
        draw_panel((float)MISSION_LIST_X1, (float)MISSION_LIST_Y1, (float)MISSION_LIST_X2, (float)MISSION_LIST_Y2, 0xB80A1018u);
        POLY_frame_draw(UC_FALSE, UC_FALSE);
        POLY_frame_init(UC_FALSE, UC_FALSE);
        draw_shadow_centred(LOC_own("No unlocked missions in this pack"), 320, 240, COL_WARN, fade);
        draw_shadow_centred(LOC_own("ESC: BACK"), 320, 448, COL_FOOTER, fade);
        return;
    }

    clamp_mission_scroll(total);
    const int sel = EXTRA_MISSIONS_selected_mission_cursor();
    const int visible = std::min(total - s_mission_scroll, MISSION_LIST_VISIBLE);

    // Pass 1: backdrop + selected row highlight.
    draw_panel((float)MISSION_LIST_X1, (float)MISSION_LIST_Y1, (float)MISSION_LIST_X2, (float)MISSION_LIST_Y2, 0xB80A1018u);
    if (sel >= s_mission_scroll && sel < s_mission_scroll + visible) {
        const float hy = (float)(MISSION_ROW_Y0 + (sel - s_mission_scroll) * MISSION_ROW_PITCH);
        draw_panel((float)(MISSION_LIST_X1 + 4), hy - 2.0f, (float)(MISSION_LIST_X2 - 4), hy + 16.0f, 0x902C4B68u);
    }
    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);

    // Pass 2: header summary + rows.
    char hdr_left[128];
    if (pack->save_progress) {
        int done = 0;
        for (const ExtraMissionEntry& m : pack->missions) {
            if (EXTRA_MISSIONS_is_mission_completed(*pack, m))
                done++;
        }
        snprintf(hdr_left, sizeof(hdr_left), "Unlocked: %d / %d   Completed: %d",
            total, (int)pack->missions.size(), done);
    } else {
        snprintf(hdr_left, sizeof(hdr_left), "Missions: %d", total);
    }
    draw_shadow_text(hdr_left, MISSION_LIST_X1 + 4, 88, COL_HEADER, fade);

    char hdr_right[48];
    snprintf(hdr_right, sizeof(hdr_right), "%d / %d", sel + 1, total);
    draw_shadow_right(hdr_right, MISSION_LIST_X2 - 4, 88, COL_ACCENT, fade);

    for (int i = 0; i < visible; i++) {
        const int row_idx = s_mission_scroll + i;
        const ExtraMissionEntry& m = pack->missions[unlocked[(size_t)row_idx]];
        const UcmMetadata& meta = EXTRA_MISSIONS_inspect_ucm(pack->dir_utf8, m.file, m.briefing_voice);
        const SLONG y = MISSION_ROW_Y0 + i * MISSION_ROW_PITCH;
        const bool is_sel = (row_idx == sel);

        // Right-aligned badges drawn from right to left.
        SLONG rx = MISSION_LIST_X2 - 10;

        if (!meta.can_launch) {
            const char* bad = "[!]";
            draw_shadow_right(bad, rx, y, COL_ERROR, fade);
            rx -= measure_text_px(bad) + 6;
        }
        if (meta.voice_wav_count > 0 || meta.briefing_voice_exists) {
            const char* vtag = "[VOICED]";
            draw_shadow_right(vtag, rx, y, COL_ACCENT, fade);
            rx -= measure_text_px(vtag) + 6;
        }
        if (pack->save_progress && EXTRA_MISSIONS_is_mission_completed(*pack, m)) {
            const char* dtag = "[DONE]";
            draw_shadow_right(dtag, rx, y, COL_DONE, fade);
            rx -= measure_text_px(dtag) + 6;
        }
        if (!m.category.empty()) {
            const std::string cat = "[" + m.category + "]";
            draw_shadow_right(cat.c_str(), rx, y, is_sel ? COL_HEADER : COL_MUTED, fade);
            rx -= measure_text_px(cat) + 8;
        }

        // Left: mission title (+ dimmed filename stem if title differs and space allows).
        std::string label = m.title;
        const std::string stem = file_stem_local(m.file);
        if (!stem.empty() && !ascii_iequal_local(m.title, stem))
            label += " (" + stem + ")";

        const SLONG avail_px = std::max<SLONG>(80, rx - (MISSION_LIST_X1 + 12) - 8);
        const std::string fit = truncate_to_px(label, avail_px);
        ULONG title_col = is_sel ? COL_WHITE : COL_DIM;
        if (!meta.can_launch && !is_sel)
            title_col = COL_MUTED;
        draw_shadow_text(fit.c_str(), MISSION_LIST_X1 + 12, y, title_col, fade);
    }

    draw_scroll_arrows(
        s_mission_scroll > 0,
        s_mission_scroll + MISSION_LIST_VISIBLE < total,
        MISSION_LIST_Y1 - 12,
        MISSION_LIST_Y2 + 2);

    draw_shadow_centred(LOC_own("ENTER: BRIEFING   PGUP/PGDN: PAGE   ESC: BACK"), 320, 450, COL_FOOTER, fade);
}

static void render_brief_screen(void)
{
    if (s_brief_is_storyboard) {
        const SWORD fade = (SWORD)std::clamp<SLONG>(255 - (fade_state << 2), 0, 255);
        const int total_lines = (int)s_brief_lines.size();
        const int max_scroll = std::max(0, total_lines - STORY_BRIEF_VISIBLE_LINES);
        s_brief_scroll = std::clamp(s_brief_scroll, 0, max_scroll);

        const int visible = std::min(total_lines - s_brief_scroll, STORY_BRIEF_VISIBLE_LINES);
        for (int i = 0; i < visible; i++) {
            const StyledLine& ln = s_brief_lines[(size_t)(s_brief_scroll + i)];
            if (!ln.text.empty()) {
                CBYTE* s = const_cast<CBYTE*>(ln.text.c_str());
                const SLONG y = STORY_BRIEF_TEXT_Y0 + i * BRIEF_LINE_PITCH;
                FONT2D_DrawString(s, STORY_BRIEF_TEXT_X + 2, y + 2, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
                FONT2D_DrawString(s, STORY_BRIEF_TEXT_X, y, fade_rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
            }
        }

        if (total_lines > STORY_BRIEF_VISIBLE_LINES) {
            if (s_brief_scroll > 0)
                DRAW2D_Tri(210, 84, 220, 94, 200, 94, fade_rgb, 0);
            if (s_brief_scroll < max_scroll)
                DRAW2D_Tri(210, 456, 220, 446, 200, 446, fade_rgb, 0);
        }

        if (!s_brief_can_launch && !s_brief_block_reason.empty()) {
            const uint64_t now = sdl3_get_ticks();
            const bool flash = (now < s_launch_error_until_ms) && ((now / 120u) & 1u);
            draw_shadow_centred(s_brief_block_reason.c_str(), 320, 450, flash ? COL_WHITE : COL_ERROR, fade);
        }
        return;
    }

    const SWORD fade = current_text_fade();

    const int total_lines = (int)s_brief_lines.size();
    const int max_scroll = std::max(0, total_lines - BRIEF_VISIBLE_LINES);
    s_brief_scroll = std::clamp(s_brief_scroll, 0, max_scroll);

    // Pass 1: dark translucent briefing panel.
    draw_panel((float)BRIEF_BOX_X1, (float)BRIEF_BOX_Y1, (float)BRIEF_BOX_X2, (float)BRIEF_BOX_Y2, 0xC8080E16u);
    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);

    // Pass 2: scrollable styled lines.
    const int visible = std::min(total_lines - s_brief_scroll, BRIEF_VISIBLE_LINES);
    for (int i = 0; i < visible; i++) {
        const StyledLine& ln = s_brief_lines[(size_t)(s_brief_scroll + i)];
        if (!ln.text.empty()) {
            draw_shadow_text(ln.text.c_str(), BRIEF_TEXT_X, BRIEF_TEXT_Y0 + i * BRIEF_LINE_PITCH, ln.colour, fade);
        }
    }

    if (total_lines > BRIEF_VISIBLE_LINES) {
        char sc_buf[48];
        snprintf(sc_buf, sizeof(sc_buf), "%d-%d / %d",
            s_brief_scroll + 1, s_brief_scroll + visible, total_lines);
        draw_shadow_right(sc_buf, BRIEF_BOX_X2 - 8, BRIEF_BOX_Y1 - 16, COL_DIM, fade);
        draw_scroll_arrows(s_brief_scroll > 0, s_brief_scroll < max_scroll, BRIEF_BOX_Y1 - 10, BRIEF_BOX_Y2 + 2);
    }

    // Bottom prompt / blocked launch banner.
    if (!s_brief_can_launch) {
        const uint64_t now = sdl3_get_ticks();
        const bool flash = (now < s_launch_error_until_ms) && ((now / 120u) & 1u);
        const std::string msg = s_brief_block_reason + "   |   " + LOC_own("ESC: BACK");
        draw_shadow_centred(msg.c_str(), 320, 450, flash ? COL_WHITE : COL_ERROR, fade);
    } else if (total_lines > BRIEF_VISIBLE_LINES) {
        draw_shadow_centred(LOC_own("ENTER: START MISSION   UP/DOWN: SCROLL   ESC: BACK"), 320, 450, COL_FOOTER, fade);
    } else {
        draw_shadow_centred(LOC_own("ENTER: START MISSION   ESC: BACK"), 320, 450, COL_FOOTER, fade);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Public UI hook implementations (missions/extra_missions.h)
// ---------------------------------------------------------------------------

void EXTRA_MISSIONS_main_menu_add(void)
{
    if (!g_feature_flags.ext_extra_missions)
        return;
    if (menu_state.items < EXTRA_MAINMENU_INSERT_IDX || menu_state.items + 1 > EXTRA_MENU_DATA_ROWS)
        return;

    // Shift items at index 3..N-1 down by 1 so index 2 remains Save Game.
    for (int i = menu_state.items; i > EXTRA_MAINMENU_INSERT_IDX; i--) {
        menu_data[i] = menu_data[i - 1];
    }

    MenuData& row = menu_data[EXTRA_MAINMENU_INSERT_IDX];
    memset(&row, 0, sizeof(row));
    row.Type = OT_BUTTON;
    row.LabelID = 0;
    row.Label = LOC_own_menu("Extra Mission");
    row.Choices = NULL;
    row.Data = FE_EXTRA_PACKS;

    SLONG w = 0;
    SLONG h = 0;
    MENUFONT_Dimensions(row.Label, w, h, -1, BIG_FONT_SCALE);
    row.X = (UWORD)(EXTRA_MENU_CENTRE_X - (w >> 1));

    menu_state.items++;
}

void EXTRA_MISSIONS_on_mode(SBYTE mode, bool bDoTransition)
{
    if (!g_feature_flags.ext_extra_missions)
        return;

    // Stop any briefing audio and clear preview overlay whenever switching screens.
    MFX_QUICK_stop();
    EXTRA_MISSIONS_clear_preview_pack_dir();

    switch (mode) {
    case FE_EXTRA_PACKS: {
        if (bDoTransition)
            FRONTEND_init_xition();
        EXTRA_MISSIONS_refresh_packs();
        menu_state.title = LOC_own_menu("Extra Mission");
        clamp_pack_scroll((int)EXTRA_MISSIONS_get_packs().size());
    } break;

    case FE_EXTRA_MISSIONS: {
        if (bDoTransition)
            FRONTEND_init_xition();
        const ExtraMissionPack* pack = EXTRA_MISSIONS_current_pack();
        if (pack) {
            set_header_title(pack->title);
            const std::vector<size_t> unlocked = EXTRA_MISSIONS_unlocked_indices(*pack);
            EXTRA_MISSIONS_set_selected_mission_cursor(EXTRA_MISSIONS_selected_mission_cursor());
            clamp_mission_scroll((int)unlocked.size());
        } else {
            menu_state.title = LOC_own_menu("Extra Mission");
        }
    } break;

    case FE_EXTRA_BRIEF: {
        FRONTEND_init_xition();
        const ExtraMissionPack* pack = EXTRA_MISSIONS_current_pack();
        const ExtraMissionEntry* mission = EXTRA_MISSIONS_current_mission();
        s_launch_error_until_ms = 0;
        if (pack && mission) {
            EXTRA_MISSIONS_set_preview_pack_dir(pack->dir_utf8);
            set_header_title(mission->title);
            const UcmMetadata& meta = EXTRA_MISSIONS_inspect_ucm(pack->dir_utf8, mission->file, mission->briefing_voice);
            build_briefing_lines(*pack, *mission, meta);

            if (!mission->briefing_voice.empty()) {
                char vpath[512];
                snprintf(vpath, sizeof(vpath), "./%s", mission->briefing_voice.c_str());
                MFX_QUICK_play(vpath);
            }
        } else {
            menu_state.title = LOC_own_menu("Extra Mission");
            s_brief_lines.clear();
            s_brief_can_launch = false;
            s_brief_block_reason = LOC_own("CANNOT LAUNCH: NO MISSION SELECTED");
        }
    } break;

    default:
        break;
    }
}

void EXTRA_MISSIONS_display_overlay(void)
{
    if (!g_feature_flags.ext_extra_missions)
        return;

    switch (menu_state.mode) {
    case FE_EXTRA_PACKS:
        render_packs_screen();
        break;
    case FE_EXTRA_MISSIONS:
        render_missions_screen();
        break;
    case FE_EXTRA_BRIEF:
        render_brief_screen();
        break;
    default:
        break;
    }
}

bool EXTRA_MISSIONS_handle_input(SLONG input, UBYTE any_button, UBYTE* out_res)
{
    if (!g_feature_flags.ext_extra_missions)
        return false;

    const SBYTE mode = menu_state.mode;
    if (mode != FE_EXTRA_PACKS && mode != FE_EXTRA_MISSIONS && mode != FE_EXTRA_BRIEF)
        return false;

    if (out_res)
        *out_res = 0;

    const bool confirm = input_key_just_pressed(ACT_MENU_CONFIRM_1_KKEY)
        || input_key_just_pressed(ACT_MENU_CONFIRM_2_KKEY)
        || input_key_just_pressed(ACT_MENU_CONFIRM_3_KKEY)
        || (any_button != 0);
    const bool cancel = input_key_just_pressed(ACT_MENU_CANCEL_KKEY)
        || ((input & INPUT_MASK_CANCEL) != 0);
    const bool page_up = input_key_just_pressed(ACT_MENU_FORM_PAGE_UP_KKEY);
    const bool page_dn = input_key_just_pressed(ACT_MENU_FORM_PAGE_DOWN_KKEY);
    const bool home_key = input_key_just_pressed(ACT_MENU_PAGE_FIRST_KKEY);
    const bool end_key = input_key_just_pressed(ACT_MENU_PAGE_LAST_KKEY);
    const bool nav_up = (input & INPUT_MASK_FORWARDS) != 0;
    const bool nav_dn = (input & INPUT_MASK_BACKWARDS) != 0;
    const bool nav_lt = (input & INPUT_MASK_LEFT) != 0;
    const bool nav_rt = (input & INPUT_MASK_RIGHT) != 0;

    if (cancel) {
        if (fade_mode != 6)
            MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        if (fade_mode == 2) {
            fade_mode = 1;
            menu_mode_queued = menu_state.mode;
            return true;
        }
        if (mode == FE_EXTRA_BRIEF) {
            MFX_QUICK_stop();
            EXTRA_MISSIONS_clear_preview_pack_dir();
        }
        menu_mode_queued = menu_state.stackpos ? FE_BACK : FE_MAINMENU;
        fade_mode = 6;
        FRONTEND_kibble_flurry();
        return true;
    }

    if (mode == FE_EXTRA_PACKS) {
        const std::vector<ExtraMissionPack>& packs = EXTRA_MISSIONS_get_packs();
        const int total = (int)packs.size();
        if (total > 0) {
            int sel = EXTRA_MISSIONS_selected_pack_index();
            int next_sel = sel;
            if (home_key)
                next_sel = 0;
            else if (end_key)
                next_sel = total - 1;
            else if (page_up)
                next_sel = std::max(0, sel - PACK_LIST_VISIBLE);
            else if (page_dn)
                next_sel = std::min(total - 1, sel + PACK_LIST_VISIBLE);
            else if (nav_up)
                next_sel = (sel > 0) ? (sel - 1) : (total - 1);
            else if (nav_dn)
                next_sel = (sel + 1 < total) ? (sel + 1) : 0;

            if (next_sel != sel) {
                MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
                EXTRA_MISSIONS_set_selected_pack_index(next_sel);
                clamp_pack_scroll(total);
            }

            if (confirm && (fade_mode & 3) != 2) {
                MFX_play_stereo(0, S_MENU_CLICK_END, MFX_REPLACE);
                FRONTEND_stop_xition();
                int init_cursor = 0;
                const ExtraMissionPack* chosen = EXTRA_MISSIONS_current_pack();
                if (chosen && chosen->is_storyboard) {
                    const std::vector<size_t> unlocked = EXTRA_MISSIONS_unlocked_indices(*chosen);
                    for (size_t u = 0; u < unlocked.size(); u++) {
                        if (!EXTRA_MISSIONS_is_mission_completed(*chosen, chosen->missions[unlocked[u]])) {
                            init_cursor = (int)u;
                            break;
                        }
                    }
                }
                EXTRA_MISSIONS_set_selected_mission_cursor(init_cursor);
                s_mission_scroll = 0;
                FRONTEND_kibble_flurry();
                menu_mode_queued = FE_EXTRA_MISSIONS;
                fade_mode = 2;
            }
        }
        return true;
    }

    if (mode == FE_EXTRA_MISSIONS) {
        const ExtraMissionPack* pack = EXTRA_MISSIONS_current_pack();
        const std::vector<size_t> unlocked = pack ? EXTRA_MISSIONS_unlocked_indices(*pack) : std::vector<size_t> {};
        const int total = (int)unlocked.size();
        if (total > 0) {
            if (EXTRA_MISSIONS_current_pack_uses_map()) {
                const std::vector<MapDistrictView> views = build_map_districts(*pack, unlocked);
                if (!views.empty()) {
                    int sel_view = 0;
                    int sel_local = 0;
                    find_map_selection(views, EXTRA_MISSIONS_selected_mission_cursor(), sel_view, sel_local);

                    int next_view = sel_view;
                    int next_local = sel_local;

                    if (nav_lt && sel_view > 0) {
                        next_view = sel_view - 1;
                        next_local = 0;
                        for (size_t j = 0; j < views[(size_t)next_view].unlocked_cursors.size(); j++) {
                            const size_t midx = unlocked[(size_t)views[(size_t)next_view].unlocked_cursors[j]];
                            if (!EXTRA_MISSIONS_is_mission_completed(*pack, pack->missions[midx])) {
                                next_local = (int)j;
                                break;
                            }
                        }
                    } else if (nav_rt && sel_view + 1 < (int)views.size()) {
                        next_view = sel_view + 1;
                        next_local = 0;
                        for (size_t j = 0; j < views[(size_t)next_view].unlocked_cursors.size(); j++) {
                            const size_t midx = unlocked[(size_t)views[(size_t)next_view].unlocked_cursors[j]];
                            if (!EXTRA_MISSIONS_is_mission_completed(*pack, pack->missions[midx])) {
                                next_local = (int)j;
                                break;
                            }
                        }
                    } else if (nav_up && sel_local > 0) {
                        next_local = sel_local - 1;
                    } else if (nav_dn && sel_local + 1 < (int)views[(size_t)sel_view].unlocked_cursors.size()) {
                        next_local = sel_local + 1;
                    }

                    if (next_view != sel_view || next_local != sel_local) {
                        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
                        EXTRA_MISSIONS_set_selected_mission_cursor(views[(size_t)next_view].unlocked_cursors[(size_t)next_local]);
                    }
                }
            } else {
                int sel = EXTRA_MISSIONS_selected_mission_cursor();
                int next_sel = sel;
                if (home_key)
                    next_sel = 0;
                else if (end_key)
                    next_sel = total - 1;
                else if (page_up)
                    next_sel = std::max(0, sel - MISSION_LIST_VISIBLE);
                else if (page_dn)
                    next_sel = std::min(total - 1, sel + MISSION_LIST_VISIBLE);
                else if (nav_up)
                    next_sel = (sel > 0) ? (sel - 1) : (total - 1);
                else if (nav_dn)
                    next_sel = (sel + 1 < total) ? (sel + 1) : 0;

                if (next_sel != sel) {
                    MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
                    EXTRA_MISSIONS_set_selected_mission_cursor(next_sel);
                    clamp_mission_scroll(total);
                }
            }

            if (confirm && (fade_mode & 3) != 2) {
                MFX_play_stereo(0, S_MENU_CLICK_END, MFX_REPLACE);
                FRONTEND_stop_xition();
                FRONTEND_kibble_flurry();
                menu_mode_queued = FE_EXTRA_BRIEF;
                fade_mode = 2;
            }
        }
        return true;
    }

    if (mode == FE_EXTRA_BRIEF) {
        const int vis_lines = s_brief_is_storyboard ? STORY_BRIEF_VISIBLE_LINES : BRIEF_VISIBLE_LINES;
        const int max_scroll = std::max(0, (int)s_brief_lines.size() - vis_lines);
        if (max_scroll > 0) {
            int next_scroll = s_brief_scroll;
            if (home_key)
                next_scroll = 0;
            else if (end_key)
                next_scroll = max_scroll;
            else if (page_up)
                next_scroll = std::max(0, s_brief_scroll - BRIEF_PAGE_STEP);
            else if (page_dn)
                next_scroll = std::min(max_scroll, s_brief_scroll + BRIEF_PAGE_STEP);
            else if (nav_up)
                next_scroll = std::max(0, s_brief_scroll - 1);
            else if (nav_dn)
                next_scroll = std::min(max_scroll, s_brief_scroll + 1);

            if (next_scroll != s_brief_scroll) {
                s_brief_scroll = next_scroll;
                MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            }
        }

        if (confirm && (fade_mode & 3) != 2) {
            if (!s_brief_can_launch) {
                MFX_play_stereo(0, S_MENU_CLICK_END, MFX_REPLACE);
                s_launch_error_until_ms = sdl3_get_ticks() + 1200u;
                return true;
            }
            MFX_play_stereo(0, S_MENU_CLICK_END, MFX_REPLACE);
            FRONTEND_stop_xition();
            MFX_QUICK_stop();
            if (out_res)
                *out_res = (UBYTE)FE_START;
        }
        return true;
    }

    return true;
}
