#include "achievements/achievements.h"
#include "achievements/achievements_backend.h"
#include "achievements/achievements_catalog.h"
#include "achievements/achievements_internal.h"

#include "assets/sound_id.h"
#include "engine/audio/mfx.h"
#include "engine/graphics/pipeline/draw2d.h"
#include "engine/graphics/pipeline/poly.h"
#include "engine/graphics/pipeline/polypage.h"
#include "engine/graphics/text/font2d.h"
#include "engine/graphics/text/menufont.h"
#include "engine/graphics/ui_coords.h"
#include "engine/input/input_frame.h"
#include "engine/platform/sdl3_bridge.h"
#include "feature_flags.h"
#include "game/action_map/act_menu.h"
#include "game/input_actions.h"
#include "localization/localization.h"
#include "ui/frontend/frontend.h"
#include "ui/frontend/frontend_globals.h"
#include "ui/hud/panel.h"
#include "ui/menus/gamemenu_globals.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Layout & visual constants (640x480 virtual UI space)
// ---------------------------------------------------------------------------

constexpr int MENU_DATA_MAX_ROWS = (int)(sizeof(menu_data) / sizeof(menu_data[0]));
constexpr int MENU_CENTRE_X = 320;
constexpr int MAINMENU_FALLBACK_INSERT_IDX = 3; // after Save Game (index 2)

// Browser frame
constexpr float BOX_X1 = 24.0f;
constexpr float BOX_X2 = 616.0f;
constexpr float TABS_Y1 = 86.0f;
constexpr float TABS_Y2 = 110.0f;
constexpr float LIST_Y1 = 114.0f;
constexpr float LIST_Y2 = 342.0f;
constexpr int LIST_VISIBLE_ROWS = 5;
constexpr float LIST_ROW_Y0 = 120.0f;
constexpr float LIST_ROW_PITCH = 44.0f;
constexpr float LIST_ICON_SIZE = 36.0f;
constexpr float DETAIL_Y1 = 348.0f;
constexpr float DETAIL_Y2 = 442.0f;
constexpr float DETAIL_ICON_SIZE = 56.0f;
constexpr SLONG DETAIL_WRAP_WIDTH = 496;
constexpr SLONG LIST_TITLE_MAX_PX = 440;
constexpr float PROG_BAR_W = 132.0f;
constexpr float PROG_BAR_H = 8.0f;

// Bottom-right unlock toast
constexpr float TOAST_W = 282.0f;
constexpr float TOAST_H = 66.0f;
constexpr float TOAST_MARGIN_X = 14.0f;
constexpr float TOAST_MARGIN_Y = 14.0f;
constexpr float TOAST_SLIDE_OFFSET_Y = 82.0f;
constexpr float TOAST_ICON_SIZE = 46.0f;
constexpr SLONG TOAST_TITLE_WRAP_W = 212;
constexpr uint64_t TOAST_SLIDE_IN_MS = 350;
constexpr uint64_t TOAST_HOLD_MS = 3500;
constexpr uint64_t TOAST_FADE_OUT_MS = 450;
constexpr uint64_t TOAST_TOTAL_MS = TOAST_SLIDE_IN_MS + TOAST_HOLD_MS + TOAST_FADE_OUT_MS;

// Palette (0xRRGGBB for FONT2D, 0xAARRGGBB for PANEL_draw_quad)
constexpr ULONG COL_WHITE = 0xFFFFFFu;
constexpr ULONG COL_GOLD = 0xFFE088u;
constexpr ULONG COL_ACCENT = 0x77DDFFu;
constexpr ULONG COL_DONE = 0x66FF88u;
constexpr ULONG COL_DIM = 0x99AABBu;
constexpr ULONG COL_MUTED = 0x778899u;
constexpr ULONG COL_WARN = 0xFF6655u;
constexpr ULONG COL_FOOTER = 0xDDDDDDu;

constexpr ULONG BG_PANEL = 0xC40A1018u;
constexpr ULONG BG_DETAIL = 0xD2080E16u;
constexpr ULONG BG_ROW_SEL = 0x902C4B68u;
constexpr ULONG BG_TAB_SEL = 0xA82B4C7Eu;
constexpr ULONG BG_PROG_TRACK = 0x901C2634u;
constexpr ULONG BG_PROG_FILL = 0xE03AA8D8u;
constexpr ULONG BG_PROG_DONE = 0xE046C878u;
constexpr ULONG BG_TOAST = 0xE40B1320u;
constexpr ULONG BG_TOAST_BORDER = 0xE8D9A426u;

// ---------------------------------------------------------------------------
// Filter tabs & browser state
// ---------------------------------------------------------------------------

enum class FilterTab : int {
    CurrentMission = 0,
    All = 1,
    Missions = 2,
    General = 3,
    Unlocked = 4
};

struct BrowserState {
    bool in_pause = false;
    std::vector<FilterTab> tabs;
    int tab_idx = 0;
    std::vector<int> items; // indices into ACHIEVEMENTS_catalog()
    int selected = 0;
    int scroll = 0;
};

BrowserState s_browser;

// Bottom-right toast FIFO queue
struct ActiveToast {
    int catalog_idx = -1;
    uint64_t start_ms = 0;
};

std::deque<int> s_toast_queue;
ActiveToast s_active_toast;

// ---------------------------------------------------------------------------
// Atlas UV & drawing helpers
// ---------------------------------------------------------------------------

void draw_achievement_icon(float x, float y, float size, uint16_t icon_index, bool unlocked, UBYTE alpha)
{
    const int slot = unlocked
        ? static_cast<int>(icon_index)
        : (ACHIEVEMENTS_ATLAS_LOCKED_ROW_OFFSET * ACHIEVEMENTS_ATLAS_COLS + static_cast<int>(icon_index));
    const int col = slot % ACHIEVEMENTS_ATLAS_COLS;
    const int row = slot / ACHIEVEMENTS_ATLAS_COLS;

    constexpr float cell_uv = static_cast<float>(ACHIEVEMENTS_ATLAS_CELL_PX) / static_cast<float>(ACHIEVEMENTS_ATLAS_PX);
    // Half-texel inset prevents bleeding from adjacent atlas cells under bilinear/mip filtering.
    constexpr float inset = 0.5f / static_cast<float>(ACHIEVEMENTS_ATLAS_PX);

    const float u1 = col * cell_uv + inset;
    const float v1 = row * cell_uv + inset;
    const float u2 = (col + 1) * cell_uv - inset;
    const float v2 = (row + 1) * cell_uv - inset;

    const ULONG colour = (static_cast<ULONG>(alpha) << 24) | 0x00FFFFFFu;
    PANEL_draw_quad(x, y, x + size, y + size, POLY_PAGE_ACHIEVEMENTS, colour, u1, v1, u2, v2);
}

ULONG scale_alpha(ULONG argb, float factor)
{
    const float clamped = std::clamp(factor, 0.0f, 1.0f);
    const ULONG base_a = (argb >> 24) & 0xFFu;
    const ULONG a = static_cast<ULONG>(static_cast<float>(base_a) * clamped);
    return (a << 24) | (argb & 0x00FFFFFFu);
}

void draw_shadow_text(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade)
{
    if (!text || !text[0])
        return;
    CBYTE* s = const_cast<CBYTE*>(text);
    FONT2D_DrawString(s, x + 1, y + 1, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
    FONT2D_DrawString(s, x, y, rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
}

void draw_shadow_centred(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade)
{
    if (!text || !text[0])
        return;
    CBYTE* s = const_cast<CBYTE*>(text);
    FONT2D_DrawStringCentred(s, x + 1, y + 1, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
    FONT2D_DrawStringCentred(s, x, y, rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
}

void draw_shadow_right(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade)
{
    if (!text || !text[0])
        return;
    CBYTE* s = const_cast<CBYTE*>(text);
    FONT2D_DrawStringRightJustifyNoWrap(s, x + 1, y + 1, 0x000000, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
    FONT2D_DrawStringRightJustifyNoWrap(s, x, y, rgb, SMALL_FONT_SCALE, POLY_PAGE_FONT2D, fade);
}

SLONG measure_text_px(const std::string& s)
{
    SLONG w = 0;
    for (unsigned char c : s) {
        w += FONT2D_GetLetterWidth(static_cast<CBYTE>(c));
    }
    return w;
}

std::string truncate_to_px(const std::string& s, SLONG max_px)
{
    if (max_px <= 0)
        return "";
    SLONG w = 0;
    size_t i = 0;
    for (; i < s.size(); ++i) {
        const SLONG cw = FONT2D_GetLetterWidth(static_cast<CBYTE>(s[i]));
        if (w + cw > max_px)
            break;
        w += cw;
    }
    if (i == s.size())
        return s;

    const SLONG ell_w = FONT2D_GetLetterWidth('.') * 3;
    while (i > 0 && w + ell_w > max_px) {
        --i;
        w -= FONT2D_GetLetterWidth(static_cast<CBYTE>(s[i]));
    }
    return s.substr(0, i) + "...";
}

std::vector<std::string> wrap_text_lines(const char* text, SLONG max_px, int max_lines)
{
    std::vector<std::string> lines;
    if (!text || !text[0] || max_px <= 0 || max_lines <= 0)
        return lines;

    std::string cur;
    const char* p = text;
    while (*p) {
        while (*p == ' ')
            ++p;
        if (!*p)
            break;
        const char* start = p;
        while (*p && *p != ' ' && *p != '\n')
            ++p;
        std::string word(start, static_cast<size_t>(p - start));

        std::string cand = cur.empty() ? word : (cur + " " + word);
        if (measure_text_px(cand) <= max_px) {
            cur = std::move(cand);
        } else {
            if (!cur.empty()) {
                lines.push_back(std::move(cur));
                if (static_cast<int>(lines.size()) >= max_lines) {
                    lines.back() = truncate_to_px(lines.back() + " " + word, max_px);
                    return lines;
                }
            }
            cur = truncate_to_px(word, max_px);
        }
        if (*p == '\n') {
            ++p;
            if (!cur.empty()) {
                lines.push_back(std::move(cur));
                cur.clear();
                if (static_cast<int>(lines.size()) >= max_lines)
                    return lines;
            }
        }
    }
    if (!cur.empty() && static_cast<int>(lines.size()) < max_lines) {
        lines.push_back(std::move(cur));
    }
    return lines;
}

const char* tab_label(FilterTab tab)
{
    switch (tab) {
    case FilterTab::CurrentMission:
        return LOC_own("Current Mission");
    case FilterTab::All:
        return LOC_own("All");
    case FilterTab::Missions:
        return LOC_own("Missions");
    case FilterTab::General:
        return LOC_own("General");
    case FilterTab::Unlocked:
        return LOC_own("Unlocked");
    }
    return "";
}

const char* category_label(AchievementCategory cat)
{
    switch (cat) {
    case AchievementCategory::General:
        return LOC_own("General");
    case AchievementCategory::Missions:
        return LOC_own("Mission");
    }
    return "";
}

const char* mission_tag_text(const AchievementDef& def)
{
    if (!def.mission_label)
        return LOC_own("Any Mission");
    if (std::strcmp(def.mission_label, "Driving Exam") == 0)
        return LOC_own("Driving Exam");
    if (std::strcmp(def.mission_label, "Combat Exam") == 0)
        return LOC_own("Combat Exam");
    if (std::strcmp(def.mission_label, "3 Missions") == 0)
        return LOC_own("3 Missions");
    return def.mission_label;
}

int count_unlocked_total(void)
{
    IAchievementBackend* be = ACHIEVEMENTS_backend();
    if (!be)
        return 0;
    const AchievementDef* cat = ACHIEVEMENTS_catalog();
    int n = 0;
    for (size_t i = 0; i < ACHIEVEMENT_COUNT; ++i) {
        if (be->is_unlocked(cat[i].api_name))
            ++n;
    }
    return n;
}

void rebuild_filtered_items(void)
{
    s_browser.items.clear();
    if (s_browser.tabs.empty())
        return;

    const FilterTab tab = s_browser.tabs[s_browser.tab_idx];
    const AchievementDef* cat = ACHIEVEMENTS_catalog();
    IAchievementBackend* be = ACHIEVEMENTS_backend();
    const char* cur_leaf = ACHIEVEMENTS_current_mission_leaf();

    for (size_t i = 0; i < ACHIEVEMENT_COUNT; ++i) {
        const AchievementDef& def = cat[i];
        bool match = false;
        switch (tab) {
        case FilterTab::CurrentMission:
            match = ACHIEVEMENTS_current_is_vanilla_campaign()
                && ACHIEVEMENTS_matches_mission(def, cur_leaf);
            break;
        case FilterTab::All:
            match = true;
            break;
        case FilterTab::Missions:
            match = (def.category == AchievementCategory::Missions);
            break;
        case FilterTab::General:
            match = (def.category == AchievementCategory::General);
            break;
        case FilterTab::Unlocked:
            match = be && be->is_unlocked(def.api_name);
            break;
        }
        if (match)
            s_browser.items.push_back(static_cast<int>(i));
    }

    s_browser.selected = 0;
    s_browser.scroll = 0;
}

void open_browser(bool in_pause)
{
    s_browser.in_pause = in_pause;
    s_browser.tabs.clear();

    if (in_pause) {
        s_browser.tabs.push_back(FilterTab::CurrentMission);
    }
    s_browser.tabs.push_back(FilterTab::All);
    s_browser.tabs.push_back(FilterTab::Missions);
    s_browser.tabs.push_back(FilterTab::General);
    s_browser.tabs.push_back(FilterTab::Unlocked);

    s_browser.tab_idx = 0;
    rebuild_filtered_items();
}

void clamp_scroll(void)
{
    const int n = static_cast<int>(s_browser.items.size());
    if (n <= 0) {
        s_browser.selected = 0;
        s_browser.scroll = 0;
        return;
    }
    s_browser.selected = std::clamp(s_browser.selected, 0, n - 1);
    if (s_browser.selected < s_browser.scroll)
        s_browser.scroll = s_browser.selected;
    if (s_browser.selected >= s_browser.scroll + LIST_VISIBLE_ROWS)
        s_browser.scroll = s_browser.selected - LIST_VISIBLE_ROWS + 1;
    const int max_scroll = std::max(0, n - LIST_VISIBLE_ROWS);
    s_browser.scroll = std::clamp(s_browser.scroll, 0, max_scroll);
}

void handle_browser_nav(bool nav_up, bool nav_dn, bool nav_lt, bool nav_rt,
    bool page_up, bool page_dn, bool home_key, bool end_key)
{
    if (!s_browser.tabs.empty()) {
        if (nav_lt) {
            s_browser.tab_idx = (s_browser.tab_idx > 0)
                ? (s_browser.tab_idx - 1)
                : static_cast<int>(s_browser.tabs.size()) - 1;
            rebuild_filtered_items();
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            return;
        }
        if (nav_rt) {
            s_browser.tab_idx = (s_browser.tab_idx + 1) % static_cast<int>(s_browser.tabs.size());
            rebuild_filtered_items();
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            return;
        }
    }

    const int n = static_cast<int>(s_browser.items.size());
    if (n <= 0)
        return;

    int next = s_browser.selected;
    if (home_key)
        next = 0;
    else if (end_key)
        next = n - 1;
    else if (page_up)
        next = std::max(0, next - LIST_VISIBLE_ROWS);
    else if (page_dn)
        next = std::min(n - 1, next + LIST_VISIBLE_ROWS);
    else if (nav_up)
        next = (next > 0) ? (next - 1) : (n - 1);
    else if (nav_dn)
        next = (next + 1 < n) ? (next + 1) : 0;

    if (next != s_browser.selected) {
        s_browser.selected = next;
        clamp_scroll();
        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
    }
}

void format_unlock_date(int64_t unix_sec, char* out, size_t out_size)
{
    if (unix_sec <= 0) {
        out[0] = '\0';
        return;
    }
    const std::time_t tt = static_cast<std::time_t>(unix_sec);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    std::snprintf(out, out_size, "%04d-%02d-%02d",
        tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday);
}

// Renders the shared Achievements browser inside an already-initialized POLY frame.
// `alpha_factor` in [0..1] handles frontend fade-in/out; Pause passes 1.0f.
void render_browser_shared(float alpha_factor, bool in_pause)
{
    const SWORD text_fade = static_cast<SWORD>(std::clamp(static_cast<int>((1.0f - alpha_factor) * 255.0f), 0, 255));
    const UBYTE icon_alpha = static_cast<UBYTE>(std::clamp(static_cast<int>(alpha_factor * 255.0f), 0, 255));

    IAchievementBackend* be = ACHIEVEMENTS_backend();
    const AchievementDef* cat = ACHIEVEMENTS_catalog();
    const int n = static_cast<int>(s_browser.items.size());
    clamp_scroll();

    // ---- Pass 1: Translucent dark panels, highlights, progress bars --------
    PANEL_draw_quad(BOX_X1, TABS_Y1, BOX_X2, TABS_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_PANEL, alpha_factor));
    PANEL_draw_quad(BOX_X1, LIST_Y1, BOX_X2, LIST_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_PANEL, alpha_factor));
    PANEL_draw_quad(BOX_X1, DETAIL_Y1, BOX_X2, DETAIL_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_DETAIL, alpha_factor));

    // Active tab pill highlight
    const int num_tabs = static_cast<int>(s_browser.tabs.size());
    if (num_tabs > 0) {
        const float tab_w = (BOX_X2 - BOX_X1 - 8.0f) / static_cast<float>(num_tabs);
        const float tx1 = BOX_X1 + 4.0f + s_browser.tab_idx * tab_w;
        PANEL_draw_quad(tx1, TABS_Y1 + 2.0f, tx1 + tab_w - 2.0f, TABS_Y2 - 2.0f,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_TAB_SEL, alpha_factor));
    }

    // Selected list row highlight
    if (n > 0) {
        const int vis_idx = s_browser.selected - s_browser.scroll;
        if (vis_idx >= 0 && vis_idx < LIST_VISIBLE_ROWS) {
            const float ry = LIST_ROW_Y0 + vis_idx * LIST_ROW_PITCH;
            PANEL_draw_quad(BOX_X1 + 4.0f, ry, BOX_X2 - 4.0f, ry + LIST_ROW_PITCH - 2.0f,
                POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_ROW_SEL, alpha_factor));
        }

        // Progress bar inside bottom detail card for multi-part achievements
        const AchievementDef& sel_def = cat[s_browser.items[s_browser.selected]];
        const AchievementRecord sel_rec = be ? be->get_record(sel_def.api_name) : AchievementRecord{};
        if (sel_def.progress_max > 1) {
            const float bx = 102.0f;
            const float by = 426.0f;
            PANEL_draw_quad(bx, by, bx + PROG_BAR_W, by + PROG_BAR_H,
                POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_PROG_TRACK, alpha_factor));
            const float frac = std::clamp(
                static_cast<float>(sel_rec.progress) / static_cast<float>(sel_def.progress_max),
                0.0f, 1.0f);
            if (frac > 0.0f) {
                PANEL_draw_quad(bx, by, bx + PROG_BAR_W * frac, by + PROG_BAR_H,
                    POLY_PAGE_COLOUR_ALPHA,
                    scale_alpha(sel_rec.unlocked ? BG_PROG_DONE : BG_PROG_FILL, alpha_factor));
            }
        }
    }

    // Flush panels first so icons & text draw cleanly on top.
    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);

    // ---- Pass 2: Header, tabs, icons, list text, detail card ---------------
    if (in_pause) {
        MENUFONT_AltScope _alt_font;
        MENUFONT_fadein_draw(320, 42, 255, LOC_own_menu("Achievements"));
    }

    // Progress summary (top-right above tabs)
    const int unlocked_cnt = count_unlocked_total();
    const int pct = (unlocked_cnt * 100) / static_cast<int>(ACHIEVEMENT_COUNT);
    char summary[96];
    std::snprintf(summary, sizeof(summary), "%d / %d (%d%%)",
        unlocked_cnt, static_cast<int>(ACHIEVEMENT_COUNT), pct);
    draw_shadow_right(summary, static_cast<SLONG>(BOX_X2) - 4, 68, COL_GOLD, text_fade);

    if (in_pause && ACHIEVEMENTS_is_cheated()) {
        draw_shadow_text(LOC_own("CHEATS ACTIVE - ACHIEVEMENTS PAUSED"),
            static_cast<SLONG>(BOX_X1) + 4, 68, COL_WARN, text_fade);
    }

    // Tabs text
    if (num_tabs > 0) {
        const float tab_w = (BOX_X2 - BOX_X1 - 8.0f) / static_cast<float>(num_tabs);
        for (int t = 0; t < num_tabs; ++t) {
            const SLONG cx = static_cast<SLONG>(BOX_X1 + 4.0f + (t + 0.5f) * tab_w);
            const ULONG col = (t == s_browser.tab_idx) ? COL_WHITE : COL_DIM;
            draw_shadow_centred(tab_label(s_browser.tabs[t]), cx, static_cast<SLONG>(TABS_Y1) + 6, col, text_fade);
        }
    }

    // Scrollable list rows
    if (n == 0) {
        const FilterTab cur_tab = s_browser.tabs.empty() ? FilterTab::All : s_browser.tabs[s_browser.tab_idx];
        const char* empty_msg = (cur_tab == FilterTab::CurrentMission)
            ? LOC_own("No mission-specific achievements here.")
            : LOC_own("No achievements unlocked yet.");
        draw_shadow_centred(empty_msg, 320, 218, COL_DIM, text_fade);
    } else {
        const int visible = std::min(n - s_browser.scroll, LIST_VISIBLE_ROWS);
        for (int r = 0; r < visible; ++r) {
            const int list_idx = s_browser.scroll + r;
            const AchievementDef& def = cat[s_browser.items[list_idx]];
            const AchievementRecord rec = be ? be->get_record(def.api_name) : AchievementRecord{};
            const bool is_sel = (list_idx == s_browser.selected);
            const float ry = LIST_ROW_Y0 + r * LIST_ROW_PITCH;

            // 36x36 icon
            draw_achievement_icon(BOX_X1 + 8.0f, ry + 3.0f, LIST_ICON_SIZE, def.icon_index, rec.unlocked, icon_alpha);

            // Title + category/mission tag
            const std::string title_fit = truncate_to_px(LOC_own(def.title_en), LIST_TITLE_MAX_PX);
            const ULONG title_col = rec.unlocked ? COL_GOLD : (is_sel ? COL_WHITE : COL_DIM);
            draw_shadow_text(title_fit.c_str(), static_cast<SLONG>(BOX_X1) + 52, static_cast<SLONG>(ry) + 5, title_col, text_fade);

            char sub[128];
            std::snprintf(sub, sizeof(sub), "%s  -  %s", category_label(def.category), mission_tag_text(def));
            draw_shadow_text(sub, static_cast<SLONG>(BOX_X1) + 52, static_cast<SLONG>(ry) + 23, COL_MUTED, text_fade);

            // Right status badge
            if (rec.unlocked) {
                draw_shadow_right(LOC_own("[OK]"), static_cast<SLONG>(BOX_X2) - 10, static_cast<SLONG>(ry) + 14, COL_DONE, text_fade);
            } else if (def.progress_max > 1) {
                char pbuf[32];
                std::snprintf(pbuf, sizeof(pbuf), "%d/%d", rec.progress, def.progress_max);
                draw_shadow_right(pbuf, static_cast<SLONG>(BOX_X2) - 10, static_cast<SLONG>(ry) + 14,
                    (rec.progress > 0) ? COL_ACCENT : COL_MUTED, text_fade);
            }
        }

        // Scroll indicator triangles
        if (s_browser.scroll > 0) {
            DRAW2D_Tri(320, 112, 328, 118, 312, 118, 0xFFE088u, 0);
        }
        if (s_browser.scroll + LIST_VISIBLE_ROWS < n) {
            DRAW2D_Tri(320, 344, 328, 338, 312, 338, 0xFFE088u, 0);
        }

        // Bottom detail card for selected achievement
        const AchievementDef& sel_def = cat[s_browser.items[s_browser.selected]];
        const AchievementRecord sel_rec = be ? be->get_record(sel_def.api_name) : AchievementRecord{};

        draw_achievement_icon(BOX_X1 + 12.0f, DETAIL_Y1 + 18.0f, DETAIL_ICON_SIZE, sel_def.icon_index, sel_rec.unlocked, icon_alpha);

        const std::string detail_title = truncate_to_px(LOC_own(sel_def.title_en), DETAIL_WRAP_WIDTH);
        draw_shadow_text(detail_title.c_str(), 102, static_cast<SLONG>(DETAIL_Y1) + 10,
            sel_rec.unlocked ? COL_GOLD : COL_WHITE, text_fade);

        const std::vector<std::string> hint_lines = wrap_text_lines(LOC_own(sel_def.hint_en), DETAIL_WRAP_WIDTH, 2);
        for (size_t li = 0; li < hint_lines.size(); ++li) {
            draw_shadow_text(hint_lines[li].c_str(), 102, static_cast<SLONG>(DETAIL_Y1) + 30 + static_cast<SLONG>(li) * 16,
                COL_WHITE, text_fade);
        }

        // Bottom metadata row inside detail card
        if (sel_rec.unlocked) {
            char date_buf[32];
            format_unlock_date(sel_rec.unlocked_unix, date_buf, sizeof(date_buf));
            char meta[96];
            if (date_buf[0]) {
                std::snprintf(meta, sizeof(meta), "%s: %s", LOC_own("Unlocked"), date_buf);
            } else {
                std::snprintf(meta, sizeof(meta), "%s", LOC_own("Unlocked"));
            }
            const SLONG meta_x = (sel_def.progress_max > 1) ? static_cast<SLONG>(102.0f + PROG_BAR_W + 10.0f) : 102;
            draw_shadow_text(meta, meta_x, 422, COL_DONE, text_fade);
        } else if (sel_def.progress_max > 1) {
            char pbuf[32];
            std::snprintf(pbuf, sizeof(pbuf), "%d / %d", sel_rec.progress, sel_def.progress_max);
            draw_shadow_text(pbuf, static_cast<SLONG>(102.0f + PROG_BAR_W + 10.0f), 422, COL_ACCENT, text_fade);
        } else {
            draw_shadow_text(LOC_own("Locked"), 102, 422, COL_MUTED, text_fade);
        }

        draw_shadow_right(mission_tag_text(sel_def), static_cast<SLONG>(BOX_X2) - 10, 422, COL_DIM, text_fade);
    }

    // Footer legend
    draw_shadow_centred(LOC_own("LEFT/RIGHT: FILTER   UP/DOWN: BROWSE   ESC: BACK"), 320, 452, COL_FOOTER, text_fade);
}

} // namespace

// ---------------------------------------------------------------------------
// Toast queue & renderer
// ---------------------------------------------------------------------------

void ACHIEVEMENTS_enqueue_toast(int catalog_idx)
{
    if (!g_feature_flags.ext_achievements)
        return;
    if (catalog_idx < 0 || catalog_idx >= static_cast<int>(ACHIEVEMENT_COUNT))
        return;
    s_toast_queue.push_back(catalog_idx);
}

void ACHIEVEMENTS_draw_toast(void)
{
    if (!g_feature_flags.ext_achievements)
        return;

    const uint64_t now = sdl3_get_ticks();

    if (s_active_toast.catalog_idx >= 0) {
        if (now < s_active_toast.start_ms || (now - s_active_toast.start_ms) >= TOAST_TOTAL_MS) {
            s_active_toast.catalog_idx = -1;
        }
    }

    if (s_active_toast.catalog_idx < 0) {
        if (s_toast_queue.empty())
            return;
        s_active_toast.catalog_idx = s_toast_queue.front();
        s_toast_queue.pop_front();
        s_active_toast.start_ms = now;
        ACHIEVEMENTS_play_unlock_chime();
    }

    const uint64_t elapsed = now - s_active_toast.start_ms;
    float slide_t = 1.0f;
    float alpha = 1.0f;
    if (elapsed < TOAST_SLIDE_IN_MS) {
        const float u = static_cast<float>(elapsed) / static_cast<float>(TOAST_SLIDE_IN_MS);
        // Smooth ease-out cubic
        const float inv = 1.0f - u;
        slide_t = 1.0f - inv * inv * inv;
        alpha = u;
    } else if (elapsed > (TOAST_SLIDE_IN_MS + TOAST_HOLD_MS)) {
        const float u = static_cast<float>(elapsed - (TOAST_SLIDE_IN_MS + TOAST_HOLD_MS))
            / static_cast<float>(TOAST_FADE_OUT_MS);
        alpha = std::clamp(1.0f - u, 0.0f, 1.0f);
    }

    const float x1 = 640.0f - TOAST_W - TOAST_MARGIN_X;
    const float y1 = (480.0f - TOAST_H - TOAST_MARGIN_Y) + (1.0f - slide_t) * TOAST_SLIDE_OFFSET_Y;
    const float x2 = x1 + TOAST_W;
    const float y2 = y1 + TOAST_H;

    const AchievementDef& def = ACHIEVEMENTS_catalog()[s_active_toast.catalog_idx];
    const SWORD text_fade = static_cast<SWORD>(std::clamp(static_cast<int>((1.0f - alpha) * 255.0f), 0, 255));
    const UBYTE icon_alpha = static_cast<UBYTE>(std::clamp(static_cast<int>(alpha * 255.0f), 0, 255));

    PolyPage::UIModeScope _toast_scope(ui_coords::UIAnchor::RIGHT_BOTTOM);

    // Pass 1: Card backdrop + subtle gold accent border
    POLY_frame_init(UC_FALSE, UC_FALSE);
    PANEL_draw_quad(x1, y1, x2, y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_TOAST, alpha));
    const ULONG bcol = scale_alpha(BG_TOAST_BORDER, alpha);
    PANEL_draw_quad(x1, y1, x2, y1 + 2.0f, POLY_PAGE_COLOUR_ALPHA, bcol);
    PANEL_draw_quad(x1, y2 - 2.0f, x2, y2, POLY_PAGE_COLOUR_ALPHA, bcol);
    PANEL_draw_quad(x1, y1, x1 + 2.0f, y2, POLY_PAGE_COLOUR_ALPHA, bcol);
    PANEL_draw_quad(x2 - 2.0f, y1, x2, y2, POLY_PAGE_COLOUR_ALPHA, bcol);
    POLY_frame_draw(UC_FALSE, UC_FALSE);

    // Pass 2: Unlocked PS Magazine icon + "ACHIEVEMENT UNLOCKED" + wrapped title (up to 2 lines)
    POLY_frame_init(UC_FALSE, UC_FALSE);
    draw_achievement_icon(x1 + 10.0f, y1 + 10.0f, TOAST_ICON_SIZE, def.icon_index, /*unlocked=*/true, icon_alpha);

    const SLONG text_x = static_cast<SLONG>(x1 + 64.0f);
    draw_shadow_text(LOC_own("ACHIEVEMENT UNLOCKED"), text_x, static_cast<SLONG>(y1 + 9.0f), COL_GOLD, text_fade);

    const std::vector<std::string> lines = wrap_text_lines(LOC_own(def.title_en), TOAST_TITLE_WRAP_W, 2);
    const SLONG title_y0 = (lines.size() > 1) ? static_cast<SLONG>(y1 + 26.0f) : static_cast<SLONG>(y1 + 33.0f);
    for (size_t i = 0; i < lines.size(); ++i) {
        draw_shadow_text(lines[i].c_str(), text_x, title_y0 + static_cast<SLONG>(i) * 15, COL_WHITE, text_fade);
    }
    POLY_frame_draw(UC_FALSE, UC_FALSE);
}

// ---------------------------------------------------------------------------
// Main Menu (Frontend) integration
// ---------------------------------------------------------------------------

void ACHIEVEMENTS_main_menu_add(void)
{
    if (!g_feature_flags.ext_achievements)
        return;
    if (menu_state.items + 1 > MENU_DATA_MAX_ROWS)
        return;

    // Insert right after Extra Mission (if present), else after Save Game (index 2).
    int insert_idx = MAINMENU_FALLBACK_INSERT_IDX;
    for (int i = 0; i < menu_state.items; ++i) {
        if (menu_data[i].Data == FE_EXTRA_PACKS) {
            insert_idx = i + 1;
            break;
        }
    }
    if (insert_idx > menu_state.items)
        insert_idx = menu_state.items;

    for (int i = menu_state.items; i > insert_idx; --i) {
        menu_data[i] = menu_data[i - 1];
    }

    MenuData& row = menu_data[insert_idx];
    std::memset(&row, 0, sizeof(row));
    row.Type = OT_BUTTON;
    row.LabelID = 0;
    row.Label = LOC_own_menu("Achievements");
    row.Choices = NULL;
    row.Data = FE_ACHIEVEMENTS;

    SLONG w = 0;
    SLONG h = 0;
    MENUFONT_Dimensions(row.Label, w, h, -1, BIG_FONT_SCALE);
    row.X = static_cast<UWORD>(MENU_CENTRE_X - (w >> 1));

    menu_state.items++;
}

void ACHIEVEMENTS_on_frontend_mode(SBYTE mode, bool bDoTransition)
{
    if (!g_feature_flags.ext_achievements || mode != FE_ACHIEVEMENTS)
        return;
    if (bDoTransition)
        FRONTEND_init_xition();
    menu_state.title = LOC_own_menu("Achievements");
    open_browser(/*in_pause=*/false);
}

void ACHIEVEMENTS_frontend_display_overlay(void)
{
    if (!g_feature_flags.ext_achievements || menu_state.mode != FE_ACHIEVEMENTS)
        return;
    const float alpha = std::clamp(static_cast<float>(fade_state) / 63.0f, 0.0f, 1.0f);
    render_browser_shared(alpha, /*in_pause=*/false);
}

bool ACHIEVEMENTS_frontend_handle_input(SLONG input, UBYTE any_button, UBYTE* out_res)
{
    (void)any_button;
    if (!g_feature_flags.ext_achievements || menu_state.mode != FE_ACHIEVEMENTS)
        return false;

    if (out_res)
        *out_res = 0;

    const bool cancel = input_key_just_pressed(ACT_MENU_CANCEL_KKEY)
        || ((input & INPUT_MASK_CANCEL) != 0);
    if (cancel) {
        if (fade_mode != 6)
            MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        menu_mode_queued = menu_state.stackpos ? FE_BACK : FE_MAINMENU;
        fade_mode = 6;
        FRONTEND_kibble_flurry();
        return true;
    }

    handle_browser_nav(
        (input & INPUT_MASK_FORWARDS) != 0,
        (input & INPUT_MASK_BACKWARDS) != 0,
        (input & INPUT_MASK_LEFT) != 0,
        (input & INPUT_MASK_RIGHT) != 0,
        input_key_just_pressed(ACT_MENU_FORM_PAGE_UP_KKEY),
        input_key_just_pressed(ACT_MENU_FORM_PAGE_DOWN_KKEY),
        input_key_just_pressed(ACT_MENU_PAGE_FIRST_KKEY),
        input_key_just_pressed(ACT_MENU_PAGE_LAST_KKEY));
    return true;
}

// ---------------------------------------------------------------------------
// Pause Menu integration
// ---------------------------------------------------------------------------

void ACHIEVEMENTS_pause_menu_hook(UBYTE* row)
{
    if (!g_feature_flags.ext_achievements || !row)
        return;

    // Avoid duplicating if already present.
    for (int i = 1; i < GAMEMENU_MAX_WORDS; ++i) {
        if (row[i] == ACHIEVEMENTS_PAUSE_WORD_SENTINEL)
            return;
    }

    // Append into first free slot in word[1..GAMEMENU_MAX_WORDS-1].
    for (int i = 1; i < GAMEMENU_MAX_WORDS; ++i) {
        if (row[i] == 0) {
            row[i] = ACHIEVEMENTS_PAUSE_WORD_SENTINEL;
            return;
        }
    }
}

void ACHIEVEMENTS_pause_open(void)
{
    open_browser(/*in_pause=*/true);
}

bool ACHIEVEMENTS_pause_process(void)
{
    static InputAutoRepeat ar_up;
    static InputAutoRepeat ar_down;
    static InputAutoRepeat ar_left;
    static InputAutoRepeat ar_right;

    const bool up_jp = input_key_just_pressed(ACT_MENU_NAV_UP_KKEY)
        || input_key_just_pressed(ACT_MENU_NAV_UP_ALT_KKEY)
        || input_stick_just_pressed(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_UP_GDIR)
        || input_btn_just_pressed(ACT_MENU_NAV_UP_GBTN);
    const bool up_held = input_key_held(ACT_MENU_NAV_UP_KKEY)
        || input_key_held(ACT_MENU_NAV_UP_ALT_KKEY)
        || input_stick_held(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_UP_GDIR)
        || input_btn_held(ACT_MENU_NAV_UP_GBTN);
    const bool dn_jp = input_key_just_pressed(ACT_MENU_NAV_DOWN_KKEY)
        || input_key_just_pressed(ACT_MENU_NAV_DOWN_ALT_KKEY)
        || input_stick_just_pressed(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_DOWN_GDIR)
        || input_btn_just_pressed(ACT_MENU_NAV_DOWN_GBTN);
    const bool dn_held = input_key_held(ACT_MENU_NAV_DOWN_KKEY)
        || input_key_held(ACT_MENU_NAV_DOWN_ALT_KKEY)
        || input_stick_held(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_DOWN_GDIR)
        || input_btn_held(ACT_MENU_NAV_DOWN_GBTN);

    const bool lt_jp = input_key_just_pressed(ACT_MENU_NAV_LEFT_KKEY)
        || input_key_just_pressed(ACT_MENU_NAV_LEFT_ALT_KKEY)
        || input_stick_just_pressed(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_LEFT_GDIR)
        || input_btn_just_pressed(ACT_MENU_NAV_LEFT_GBTN);
    const bool lt_held = input_key_held(ACT_MENU_NAV_LEFT_KKEY)
        || input_key_held(ACT_MENU_NAV_LEFT_ALT_KKEY)
        || input_stick_held(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_LEFT_GDIR)
        || input_btn_held(ACT_MENU_NAV_LEFT_GBTN);
    const bool rt_jp = input_key_just_pressed(ACT_MENU_NAV_RIGHT_KKEY)
        || input_key_just_pressed(ACT_MENU_NAV_RIGHT_ALT_KKEY)
        || input_stick_just_pressed(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_RIGHT_GDIR)
        || input_btn_just_pressed(ACT_MENU_NAV_RIGHT_GBTN);
    const bool rt_held = input_key_held(ACT_MENU_NAV_RIGHT_KKEY)
        || input_key_held(ACT_MENU_NAV_RIGHT_ALT_KKEY)
        || input_stick_held(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_RIGHT_GDIR)
        || input_btn_held(ACT_MENU_NAV_RIGHT_GBTN);

    bool nav_up = ar_up.tick_combined(up_jp, up_held);
    bool nav_dn = ar_down.tick_combined(dn_jp, dn_held);
    if (up_held && dn_held) {
        nav_up = false;
        nav_dn = false;
    }

    bool nav_lt = ar_left.tick_combined(lt_jp, lt_held);
    bool nav_rt = ar_right.tick_combined(rt_jp, rt_held);
    if (lt_held && rt_held) {
        nav_lt = false;
        nav_rt = false;
    }

    handle_browser_nav(
        nav_up, nav_dn, nav_lt, nav_rt,
        input_key_just_pressed(ACT_MENU_FORM_PAGE_UP_KKEY),
        input_key_just_pressed(ACT_MENU_FORM_PAGE_DOWN_KKEY),
        input_key_just_pressed(ACT_MENU_PAGE_FIRST_KKEY),
        input_key_just_pressed(ACT_MENU_PAGE_LAST_KKEY));
    return false;
}

void ACHIEVEMENTS_pause_draw(void)
{
    if (!g_feature_flags.ext_achievements)
        return;
    render_browser_shared(1.0f, /*in_pause=*/true);
}
