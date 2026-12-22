// Unified Settings Menu — shared 5-tab UI for Main Menu (FE_SETTINGS) and
// Pause Menu (GAMEMENU_MENU_TYPE_SETTINGS). Mirrors achievements_ui.cpp visual
// and input patterns in virtual 640x480 space.
//
// All user-facing strings are static string literals routed through LOC_own()
// or LOC_own_menu() so localization mods and make_testmod.py discover them.

#include "settings/settings.h"
#include "settings/settings_internal.h"

#include "assets/sound_id.h"
#include "engine/audio/mfx.h"
#include "engine/graphics/pipeline/poly.h"
#include "engine/graphics/pipeline/polypage.h"
#include "engine/graphics/text/font2d.h"
#include "engine/graphics/text/menufont.h"
#include "engine/graphics/ui_coords.h"
#include "engine/input/input_frame.h"
#include "engine/input/keyboard_globals.h"
#include "engine/platform/sdl3_bridge.h"
#include "feature_flags.h"
#include "game/action_map/act_menu.h"
#include "game/action_map/input_codes.h"
#include "game/input_actions.h"
#include "keybinds/keybinds.h"
#include "localization/localization.h"
#include "ui/frontend/frontend.h"
#include "ui/frontend/frontend_globals.h"
#include "ui/hud/panel.h"
#include "ui/input_glyphs/input_glyphs.h"
#include "ui/input_glyphs/input_prompt_map.h"
#include "ui/menus/gamemenu_globals.h"
#include "version.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Layout & visual constants (640x480 virtual UI space)
// ---------------------------------------------------------------------------

constexpr float VIRTUAL_SCREEN_W = 640.0f;
constexpr float VIRTUAL_SCREEN_H = 480.0f;
constexpr SLONG VIRTUAL_CENTRE_X = 320;
constexpr SLONG PAUSE_TITLE_Y = 40;

constexpr float FE_FADE_MAX = 63.0f;
constexpr float MAX_BYTE_F = 255.0f;
constexpr int MAX_BYTE_I = 255;
constexpr UBYTE FE_FADE_OUT_BACK = 6; // fade_mode = 2 (out) | 4 (back)
constexpr UBYTE FE_FADE_OUT_MASK = 3;
constexpr UBYTE FE_FADE_OUT_STATE = 2;
constexpr int ASCII_LIMIT = 0x80;
constexpr int32_t STICK_AXIS_CENTER = 32768;

// Pause-menu word[] capacity (shared constant from gamemenu_globals.h).
constexpr int PAUSE_MENU_WORD_CAP = GAMEMENU_MAX_WORDS;

// Outer panel frame
constexpr float BOX_X1 = 24.0f;
constexpr float BOX_X2 = 616.0f;
constexpr float BOX_PAD_X = 4.0f;
constexpr float BORDER_THICKNESS = 2.0f;

// Tab bar
constexpr float TABS_Y1 = 86.0f;
constexpr float TABS_Y2 = 110.0f;
constexpr float TAB_INSET_Y = 2.0f;
constexpr float TAB_GAP_X = 2.0f;
constexpr SLONG TAB_TEXT_Y_OFFSET = 6;

// Scrollable settings list
constexpr float LIST_Y1 = 114.0f;
constexpr float LIST_Y2 = 376.0f;
constexpr int LIST_VISIBLE_ROWS = 9;
constexpr float LIST_ROW_Y0 = 119.0f;
constexpr float LIST_ROW_PITCH = 28.0f;
constexpr float LIST_ROW_H = 26.0f;
constexpr SLONG ROW_LABEL_X = static_cast<SLONG>(BOX_X1) + 14;
constexpr SLONG ROW_VALUE_RIGHT_X = static_cast<SLONG>(BOX_X2) - 14;
constexpr SLONG ROW_TEXT_Y_OFFSET = 6;
constexpr SLONG ROW_LABEL_MAX_PX = 270;
constexpr SLONG ROW_RESTART_TAG_GAP_PX = 10;

// Scrollbar track, proportional thumb, and up/down chevron indicators
// (drawn with PANEL_draw_quad on POLY_PAGE_COLOUR_ALPHA along the right edge
// of the list box; active only when total rows exceed LIST_VISIBLE_ROWS).
constexpr float SCROLLBAR_W = 6.0f;
constexpr float SCROLLBAR_MARGIN_RIGHT = 6.0f;
constexpr float SCROLLBAR_GAP_X = 4.0f;
constexpr float SCROLLBAR_X2 = BOX_X2 - SCROLLBAR_MARGIN_RIGHT;
constexpr float SCROLLBAR_X1 = SCROLLBAR_X2 - SCROLLBAR_W;
constexpr float SCROLLBAR_CENTRE_X = (SCROLLBAR_X1 + SCROLLBAR_X2) * 0.5f;
constexpr float ROW_HL_RIGHT_SCROLL_X = SCROLLBAR_X1 - SCROLLBAR_GAP_X;
constexpr SLONG ROW_VALUE_RIGHT_PAD_PX = 10; // matches BOX_X2 - BOX_PAD_X - ROW_VALUE_RIGHT_X
constexpr SLONG ROW_VALUE_RIGHT_SCROLL_X = static_cast<SLONG>(ROW_HL_RIGHT_SCROLL_X) - ROW_VALUE_RIGHT_PAD_PX;

constexpr int SCROLL_ARROW_STEPS = 3;
constexpr float SCROLL_ARROW_STEP_H = 2.0f;
constexpr float SCROLL_ARROW_HALF_WIDTHS[SCROLL_ARROW_STEPS] = { 1.0f, 2.5f, 4.0f };
constexpr float SCROLL_ARROW_TOP_Y1 = LIST_ROW_Y0;
constexpr float SCROLL_ARROW_BOT_Y2 = LIST_ROW_Y0
    + static_cast<float>(LIST_VISIBLE_ROWS - 1) * LIST_ROW_PITCH + LIST_ROW_H;
constexpr float SCROLL_ARROW_H = static_cast<float>(SCROLL_ARROW_STEPS) * SCROLL_ARROW_STEP_H;
constexpr float SCROLL_ARROW_TRACK_GAP = 4.0f;
constexpr float SCROLLBAR_TRACK_Y1 = SCROLL_ARROW_TOP_Y1 + SCROLL_ARROW_H + SCROLL_ARROW_TRACK_GAP;
constexpr float SCROLLBAR_TRACK_Y2 = SCROLL_ARROW_BOT_Y2 - SCROLL_ARROW_H - SCROLL_ARROW_TRACK_GAP;
constexpr float SCROLLBAR_MIN_THUMB_H = 24.0f;

// Inline slider bar (for Render Scale, FOV, Sensitivity, Deadzones, Volumes)
constexpr float SLIDER_X1 = 398.0f;
constexpr float SLIDER_W = 110.0f;
constexpr float SLIDER_H = 8.0f;
constexpr float SLIDER_Y_OFFSET = 9.0f;

// Info / hint strip + pending restart banner
constexpr float INFO_Y1 = 382.0f;
constexpr float INFO_Y2 = 430.0f;
constexpr SLONG INFO_TEXT_X = static_cast<SLONG>(BOX_X1) + 12;
constexpr SLONG INFO_WRAP_W = static_cast<SLONG>(BOX_X2 - BOX_X1) - 24;
constexpr SLONG INFO_LINE_PITCH = 17;
constexpr SLONG INFO_LINE0_Y = static_cast<SLONG>(INFO_Y1) + 7;

constexpr float PENDING_BAR_Y1 = INFO_Y1 + 2.0f;
constexpr float PENDING_BAR_Y2 = INFO_Y1 + 23.0f;
constexpr SLONG PENDING_TEXT_Y = static_cast<SLONG>(PENDING_BAR_Y1) + 4;
constexpr SLONG PENDING_HINT_Y = static_cast<SLONG>(INFO_Y1) + 28;
constexpr float APPLY_BTN_X2 = BOX_X2 - 6.0f;
constexpr float APPLY_BTN_MIN_W = 196.0f; // fits "Apply & Restart" with generous padding
constexpr float APPLY_BTN_MAX_W = 240.0f; // room for longer translations without crowding left notice
constexpr float APPLY_BTN_PAD_X = 14.0f;
constexpr SLONG PENDING_BAR_GAP_PX = 12;
constexpr SLONG PENDING_MIN_FONT_SCALE = 184;

// Footer controls legend & dynamic text scaling
constexpr SLONG FOOTER_Y = 442;
constexpr SLONG FOOTER_MARGIN_X = 8; // keep centred footer cleanly inside BOX_X1..BOX_X2
constexpr SLONG FOOTER_MAX_W = static_cast<SLONG>(BOX_X2 - BOX_X1) - FOOTER_MARGIN_X * 2;
constexpr SLONG FOOTER_BASE_SCALE = 208; // ~81% of SMALL_FONT_SCALE so normal & pending footers match cleanly
constexpr SLONG FOOTER_MIN_SCALE = 144;
constexpr SLONG FONT_SCALE_SHIFT = 8;
constexpr SLONG FONT_SCALE_STEP = 4;
constexpr SLONG FONT_QUAD_BOTTOM_PX = 15; // matches FONT2D_DrawLetter quad bottom (15 * scale >> 8)

// Confirmation modal (Apply & Restart vs Discard & Back)
constexpr float MODAL_X1 = 110.0f;
constexpr float MODAL_X2 = 530.0f;
constexpr float MODAL_Y1 = 156.0f;
constexpr float MODAL_Y2 = 320.0f;
constexpr SLONG MODAL_TITLE_Y = 170;
constexpr SLONG MODAL_MSG_Y = 198;
constexpr SLONG MODAL_MSG_WRAP_W = 384;
constexpr float MODAL_BTN_X1 = 154.0f;
constexpr float MODAL_BTN_X2 = 486.0f;
constexpr float MODAL_BTN0_Y1 = 246.0f;
constexpr float MODAL_BTN_H = 26.0f;
constexpr float MODAL_BTN_PITCH = 32.0f;
constexpr SLONG MODAL_BTN_TEXT_Y_OFFSET = 6;
constexpr int MODAL_OPTION_APPLY = 0;
constexpr int MODAL_OPTION_DISCARD = 1;

// Percentage display scaling
constexpr float PERCENT_SCALE = 100.0f;
constexpr int PERCENT_ROUND_MAX = 100;

// Sub-view status feedback duration (ms)
constexpr uint64_t STATUS_FEEDBACK_DURATION_MS = 2500;

// Keyboard scancode scan bounds for Key Bindings capture (0 = none)
constexpr int KB_CAPTURE_SCANCODE_MIN = 1;
constexpr int KB_CAPTURE_SCANCODE_MAX = 255;

// Key Bindings sub-view layout (shares outer BOX_X1..BOX_X2 frame)
constexpr float KB_COL_HDR_Y1 = LIST_Y1;
constexpr float KB_COL_HDR_Y2 = LIST_Y1 + 22.0f;
constexpr SLONG KB_COL_HDR_TEXT_Y = static_cast<SLONG>(KB_COL_HDR_Y1) + 4;
constexpr SLONG KB_COL_HDR_SCALE = 216;

constexpr SLONG KB_HDR_TEXT_Y = static_cast<SLONG>(TABS_Y1) + TAB_TEXT_Y_OFFSET;
constexpr SLONG KB_HDR_TOTAL_MAX_PX = ROW_VALUE_RIGHT_X - ROW_LABEL_X;
constexpr SLONG KB_HDR_MIN_GAP_PX = 16; // guaranteed horizontal gap between title and Classic gamepad note
constexpr SLONG KB_HDR_USABLE_PAIR_PX = KB_HDR_TOTAL_MAX_PX - KB_HDR_MIN_GAP_PX;
constexpr SLONG KB_HDR_TITLE_BUDGET_PX = 290; // max title share when Classic gamepad note is also shown
constexpr SLONG KB_HDR_NOTE_MIN_BUDGET_PX = KB_HDR_USABLE_PAIR_PX - KB_HDR_TITLE_BUDGET_PX;
constexpr SLONG KB_HDR_TITLE_MIN_SCALE = 176;
constexpr SLONG KB_HDR_NOTE_BASE_SCALE = KB_COL_HDR_SCALE;
constexpr SLONG KB_HDR_NOTE_MIN_SCALE = FOOTER_MIN_SCALE; // allows longer localized notes to fit without overlap

constexpr int KB_LIST_VISIBLE_ROWS = 8;
constexpr float KB_ROW_Y0 = KB_COL_HDR_Y2 + 4.0f;
constexpr float KB_ROW_PITCH = 29.0f;
constexpr float KB_ROW_H = 26.0f;
constexpr SLONG KB_ROW_TEXT_Y_OFFSET = 6;

constexpr float KB_SCROLL_ARROW_TOP_Y1 = KB_ROW_Y0;
constexpr float KB_SCROLL_ARROW_BOT_Y2 = KB_ROW_Y0
    + static_cast<float>(KB_LIST_VISIBLE_ROWS - 1) * KB_ROW_PITCH + KB_ROW_H;
constexpr float KB_SCROLL_TRACK_Y1 = KB_SCROLL_ARROW_TOP_Y1 + SCROLL_ARROW_H + SCROLL_ARROW_TRACK_GAP;
constexpr float KB_SCROLL_TRACK_Y2 = KB_SCROLL_ARROW_BOT_Y2 - SCROLL_ARROW_H - SCROLL_ARROW_TRACK_GAP;

constexpr SLONG KB_COL_ACTION_X = ROW_LABEL_X;
constexpr float KB_PILL_X1 = 344.0f; // leaves full width for "Action (Use / Sprint / Crouch)" + gap
constexpr float KB_PILL_X2 = 492.0f; // 148 px pill fits key/mouse labels and "PRESS KEY..." cleanly
constexpr SLONG KB_COL_ACTION_GAP_PX = 12; // visual spacing between action label and Key/Mouse pill
constexpr SLONG KB_COL_ACTION_MAX_PX = static_cast<SLONG>(KB_PILL_X1) - KB_COL_ACTION_X - KB_COL_ACTION_GAP_PX;
constexpr SLONG KB_COL_ACTION_MIN_SCALE = 192; // gentle auto-scale floor for long localized action labels
constexpr float KB_PILL_INSET_Y = 2.0f;
constexpr SLONG KB_COL_KBM_CX = static_cast<SLONG>((KB_PILL_X1 + KB_PILL_X2) * 0.5f);
constexpr SLONG KB_PILL_TEXT_MAX_PX = static_cast<SLONG>(KB_PILL_X2 - KB_PILL_X1) - 12;
constexpr SLONG KB_PILL_MIN_SCALE = 176;
constexpr SLONG KB_COL_GP_CX = static_cast<SLONG>((KB_PILL_X2 + ROW_HL_RIGHT_SCROLL_X) * 0.5f);
constexpr float KB_GLYPH_SINGLE_H = 20.0f;
constexpr float KB_GLYPH_CHORD_H = 19.0f;
constexpr float KB_GLYPH_CHORD_GAP = 3.0f;
constexpr float KB_SECTION_RULE_H = 1.0f;
constexpr float KB_SECTION_RULE_INSET_X = 12.0f;

// About sub-view layout (shares outer BOX_X1..BOX_X2 frame)
constexpr SLONG ABOUT_INTRO_Y0 = static_cast<SLONG>(LIST_Y1) + 8;
constexpr SLONG ABOUT_INTRO_LINE2_Y = ABOUT_INTRO_Y0 + INFO_LINE_PITCH;
constexpr float ABOUT_PROJECT_LINKS_Y0 = 180.0f;
constexpr float ABOUT_ROW_PITCH = 26.0f;
constexpr float ABOUT_ROW_H = 24.0f;
constexpr SLONG ABOUT_ROW_TEXT_Y_OFFSET = 5;
constexpr float ABOUT_DIVIDER_Y = 266.0f;
constexpr float ABOUT_DIVIDER_H = 1.0f;
constexpr SLONG ABOUT_ATTRIB_HDR_Y = 274;
constexpr float ABOUT_ATTRIB_LINKS_Y0 = 296.0f;
constexpr SLONG ABOUT_LABEL_MAX_PX = 232;
constexpr SLONG ABOUT_URL_RIGHT_X = ROW_VALUE_RIGHT_X;
constexpr SLONG ABOUT_URL_MAX_PX = 310;
constexpr SLONG ABOUT_URL_MIN_SCALE = 184;
constexpr int ABOUT_PROJECT_LINK_COUNT = 3;
constexpr int ABOUT_TOTAL_LINK_COUNT = 5;

// Palette (0xRRGGBB for FONT2D, 0xAARRGGBB for PANEL_draw_quad)
constexpr ULONG COL_WHITE = 0xFFFFFFu;
constexpr ULONG COL_NORMAL = 0xCCD6E0u;
constexpr ULONG COL_GOLD = 0xFFE088u;
constexpr ULONG COL_ACCENT = 0x77DDFFu;
constexpr ULONG COL_DIM = 0x99AABBu;
constexpr ULONG COL_MUTED = 0x6E7D8Cu;
constexpr ULONG COL_FOOTER = 0xDDDDDDu;
constexpr ULONG COL_SHADOW = 0x000000u;

// Frontend vs Pause backdrops (Pause is more translucent so live 3D changes show through)
constexpr ULONG BG_PANEL_FE = 0xC80A1018u;
constexpr ULONG BG_DETAIL_FE = 0xD4080E16u;
constexpr ULONG BG_PANEL_PAUSE = 0xA80A1018u;
constexpr ULONG BG_DETAIL_PAUSE = 0xB8080E16u;

constexpr ULONG BG_TAB_SEL = 0xA82B4C7Eu;
constexpr ULONG BG_TAB_FOCUS = 0xCC3B6CA8u;
constexpr ULONG BG_TAB_BORDER = 0xE8FFE088u;
constexpr ULONG BG_ROW_SEL = 0x962C4B68u;
constexpr ULONG BG_ROW_SEL_DISABLED = 0x58242C36u;
constexpr ULONG BG_SLIDER_TRACK = 0x961C2634u;
constexpr ULONG BG_SLIDER_FILL = 0xE03AA8D8u;
constexpr ULONG BG_SLIDER_FILL_SEL = 0xF055CCFFu;
constexpr ULONG BG_SLIDER_FILL_DISABLED = 0x90465260u;
constexpr ULONG BG_SCROLL_TRACK = 0xB8202E40u;
constexpr ULONG BG_SCROLL_THUMB = 0xE84CC0F0u;
constexpr ULONG BG_SCROLL_ARROW_ACTIVE = 0xF0FFE088u;
constexpr ULONG BG_SCROLL_ARROW_DIM = 0x604A5A6Eu;
constexpr ULONG BG_PENDING_BAR = 0x90483810u;
constexpr ULONG BG_APPLY_BTN = 0xB8705418u;
constexpr ULONG BG_APPLY_BTN_FOCUS = 0xE8A87B1Cu;
constexpr ULONG BG_MODAL_DIM = 0xA8000000u;
constexpr ULONG BG_MODAL_BOX = 0xEC0C1422u;
constexpr ULONG BG_MODAL_BORDER = 0xE8D9A426u;
constexpr ULONG BG_COL_HDR = 0xB80E1824u;
constexpr ULONG BG_SECTION_ROW = 0x601A2838u;
constexpr ULONG BG_SECTION_RULE = 0xA0FFE088u;
constexpr ULONG BG_BIND_PILL = 0x96141E2Cu;
constexpr ULONG BG_BIND_PILL_SEL = 0xB81E3248u;
constexpr ULONG BG_CAPTURE_ROW = 0xA8543C10u;
constexpr ULONG BG_CAPTURE_PILL = 0xE89C6E14u;
constexpr ULONG BG_CAPTURE_BORDER = 0xFFFFE088u;
constexpr ULONG BG_DIVIDER = 0x70586E84u;

// ---------------------------------------------------------------------------
// Tabs, rows, and UI state
// ---------------------------------------------------------------------------

enum class SettingsTab : int {
    Video = 0,
    Graphics = 1,
    Controls = 2,
    Audio = 3,
    Game = 4,
    Count = 5
};

enum class RowId : int {
    // Video
    DisplayMode,
    Resolution,
    RenderScale,
    FieldOfView,
    UltrawideUnlock,
    FpsLimit,
    Vsync,
    Antialiasing,
    CrtEffect,

    // Graphics (11 live detail toggles; dead detail_perspective is excluded)
    DetailShadows,
    DetailMoonReflection,
    DetailPeopleReflection,
    DetailPuddles,
    DetailRain,
    DetailMist,
    DetailStars,
    DetailSkyline,
    DetailDirt,
    DetailCrinkles,
    DetailFilter,

    // Controls
    ControlScheme,
    KeyBindings,
    MouseSensitivity,
    MouseInvertY,
    GamepadSensitivity,
    GamepadInvertY,
    GamepadStickDeadzone,
    GamepadMenuDeadzone,

    // Audio
    AudioSfx,
    AudioAmbient,
    AudioMusic,

    // Game
    ScannerTracking,
    IntroMovies,
    Language,
    About
};

enum class SettingsSubView : int {
    None = 0,
    KeyBindings = 1,
    About = 2
};

enum class KeybindRowKind : int {
    Section = 0,
    Action = 1,
    ResetDefaults = 2
};

struct KeybindRow {
    KeybindRowKind kind;
    int value; // KeybindSection for Section; ModernAction or ClassicAction for Action
};

struct AboutLinkEntry {
    const char* display_url;
    const char* url;
};

// Exact link order required by REQ-8b: 3 project links (GitHub, Boosty, YouTube)
// followed by 2 bottom attribution source repository links.
constexpr AboutLinkEntry k_about_links[ABOUT_TOTAL_LINK_COUNT] = {
    { "github.com/GamesDevProjects", "https://github.com/GamesDevProjects" },
    { "boosty.to/gamesdev", "https://boosty.to/gamesdev" },
    { "youtube.com/@basovav", "https://www.youtube.com/@basovav" },
    { "github.com/UltimaBeaR/OpenChaos", "https://github.com/UltimaBeaR/OpenChaos" },
    { "github.com/dizzy2003/MuckyFoot-UrbanChaos", "https://github.com/dizzy2003/MuckyFoot-UrbanChaos" },
};

struct LanguageChoice {
    std::string folder; // "" for English, else mod folder name
    std::string label;  // FONT2D-renderable display label
};

struct SettingsUIState {
    bool in_pause = false;
    int tab_idx = 0;
    bool tab_bar_focused = false;
    bool apply_bar_focused = false;
    int selected_row = 0;
    int scroll = 0;

    // Staged restart-required fields (Main Menu only; untouched in Pause).
    // Fullscreen and Windowed resolutions are tracked independently so editing
    // one mode never clobbers the other mode's saved size.
    SettingsDisplayMode orig_display_mode = SettingsDisplayMode::Borderless;
    SettingsDisplayMode staged_display_mode = SettingsDisplayMode::Borderless;
    int desktop_w = 0;
    int desktop_h = 0;

    int orig_fs_w = 0;
    int orig_fs_h = 0;
    std::vector<SDL3_DisplaySize> fs_resolutions;
    int orig_fs_res_idx = 0;
    int staged_fs_res_idx = 0;

    int orig_win_w = SETTINGS_MIN_WINDOW_W;
    int orig_win_h = SETTINGS_MIN_WINDOW_H;
    std::vector<SDL3_DisplaySize> win_resolutions;
    int orig_win_res_idx = 0;
    int staged_win_res_idx = 0;

    std::vector<LanguageChoice> languages;
    int orig_lang_idx = 0;
    int staged_lang_idx = 0;

    // Pending-restart confirmation modal (Main Menu only).
    bool modal_open = false;
    int modal_selection = MODAL_OPTION_APPLY;

    // Active tab's visible row list (rebuilt when opening or switching tabs).
    std::vector<RowId> rows;

    // Shared sub-views (Key Bindings and About), identical in Main Menu & Pause.
    SettingsSubView subview = SettingsSubView::None;
    std::vector<KeybindRow> kb_rows;
    int kb_selected = 0;
    int kb_scroll = 0;
    bool kb_capturing = false;
    std::string kb_status_text;
    uint64_t kb_status_until_ms = 0;

    int about_selected = 0;
    std::string about_status_text;
    uint64_t about_status_until_ms = 0;

    // Pause Menu auto-repeat timers (reset on each open_settings).
    InputAutoRepeat ar_up;
    InputAutoRepeat ar_down;
    InputAutoRepeat ar_left;
    InputAutoRepeat ar_right;
};

SettingsUIState s_ui;

// ---------------------------------------------------------------------------
// Text & color helpers (matching achievements_ui.cpp)
// ---------------------------------------------------------------------------

ULONG scale_alpha(ULONG argb, float factor)
{
    const float clamped = std::clamp(factor, 0.0f, 1.0f);
    const ULONG base_a = (argb >> 24) & 0xFFu;
    const ULONG a = static_cast<ULONG>(static_cast<float>(base_a) * clamped);
    return (a << 24) | (argb & 0x00FFFFFFu);
}

void draw_shadow_text(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade, SLONG scale = SMALL_FONT_SCALE)
{
    if (!text || !text[0])
        return;
    CBYTE* s = const_cast<CBYTE*>(text);
    FONT2D_DrawString(s, x + 1, y + 1, COL_SHADOW, scale, POLY_PAGE_FONT2D, fade);
    FONT2D_DrawString(s, x, y, rgb, scale, POLY_PAGE_FONT2D, fade);
}

void draw_shadow_centred(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade, SLONG scale = SMALL_FONT_SCALE)
{
    if (!text || !text[0])
        return;
    CBYTE* s = const_cast<CBYTE*>(text);
    FONT2D_DrawStringCentred(s, x + 1, y + 1, COL_SHADOW, scale, POLY_PAGE_FONT2D, fade);
    FONT2D_DrawStringCentred(s, x, y, rgb, scale, POLY_PAGE_FONT2D, fade);
}

SLONG measure_text_px_scaled(const char* text, SLONG scale)
{
    if (!text)
        return 0;
    SLONG w = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
        w += (FONT2D_GetLetterWidth(static_cast<CBYTE>(*p)) * scale) >> FONT_SCALE_SHIFT;
    }
    return w;
}

SLONG measure_text_px(const std::string& s)
{
    return measure_text_px_scaled(s.c_str(), SMALL_FONT_SCALE);
}

void draw_shadow_right_scaled(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade, SLONG scale)
{
    if (!text || !text[0])
        return;
    // Measure at the target scale directly: FONT2D_DrawStringRightJustifyNoWrap
    // subtracts unscaled glyph widths, shifting scaled text too far left.
    const SLONG text_w = measure_text_px_scaled(text, scale);
    draw_shadow_text(text, x - text_w, y, rgb, fade, scale);
}

void draw_shadow_right(const char* text, SLONG x, SLONG y, ULONG rgb, SWORD fade)
{
    draw_shadow_right_scaled(text, x, y, rgb, fade, SMALL_FONT_SCALE);
}

void draw_scroll_arrow(float cx, float y_top, bool point_up, ULONG argb)
{
    for (int i = 0; i < SCROLL_ARROW_STEPS; ++i) {
        const float hw = point_up
            ? SCROLL_ARROW_HALF_WIDTHS[i]
            : SCROLL_ARROW_HALF_WIDTHS[SCROLL_ARROW_STEPS - 1 - i];
        const float y1 = y_top + static_cast<float>(i) * SCROLL_ARROW_STEP_H;
        PANEL_draw_quad(cx - hw, y1, cx + hw, y1 + SCROLL_ARROW_STEP_H,
            POLY_PAGE_COLOUR_ALPHA, argb);
    }
}

SLONG fit_font_scale(const char* text, SLONG max_px, SLONG base_scale, SLONG min_scale)
{
    if (!text || !text[0] || max_px <= 0)
        return base_scale;
    const SLONG base_w = measure_text_px_scaled(text, base_scale);
    if (base_w <= max_px)
        return base_scale;

    SLONG scale = static_cast<SLONG>((static_cast<long long>(base_scale) * max_px) / base_w);
    scale = std::clamp(scale, min_scale, base_scale);
    while (scale > min_scale && measure_text_px_scaled(text, scale) > max_px) {
        scale = std::max(min_scale, scale - FONT_SCALE_STEP);
    }
    return scale;
}

SLONG scaled_text_y_adjust(SLONG scale)
{
    const SLONG full_h = (FONT_QUAD_BOTTOM_PX * SMALL_FONT_SCALE) >> FONT_SCALE_SHIFT;
    const SLONG cur_h = (FONT_QUAD_BOTTOM_PX * scale) >> FONT_SCALE_SHIFT;
    return (full_h - cur_h) / 2;
}

std::string truncate_to_px_scaled(const std::string& s, SLONG max_px, SLONG scale)
{
    if (max_px <= 0)
        return "";
    SLONG w = 0;
    size_t i = 0;
    for (; i < s.size(); ++i) {
        const SLONG cw = (FONT2D_GetLetterWidth(static_cast<CBYTE>(s[i])) * scale) >> FONT_SCALE_SHIFT;
        if (w + cw > max_px)
            break;
        w += cw;
    }
    if (i == s.size())
        return s;

    const SLONG ell_w = ((FONT2D_GetLetterWidth('.') * scale) >> FONT_SCALE_SHIFT) * 3;
    while (i > 0 && w + ell_w > max_px) {
        --i;
        w -= (FONT2D_GetLetterWidth(static_cast<CBYTE>(s[i])) * scale) >> FONT_SCALE_SHIFT;
    }
    return s.substr(0, i) + "...";
}

std::string truncate_to_px(const std::string& s, SLONG max_px)
{
    return truncate_to_px_scaled(s, max_px, SMALL_FONT_SCALE);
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

bool same_ascii_ci(const char* a, const char* b)
{
    if (!a || !b)
        return false;
    while (*a && *b) {
        char ca = *a++;
        char cb = *b++;
        if (ca >= 'A' && ca <= 'Z')
            ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb)
            return false;
    }
    return *a == '\0' && *b == '\0';
}

bool font2d_covers_string(const char* s)
{
    if (!s || !s[0])
        return false;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
        if (*p >= ASCII_LIMIT && !LOC_font2d_mapped(static_cast<CBYTE>(*p)))
            return false;
    }
    return true;
}

std::string safe_mod_label(int mod_idx)
{
    const char* display = LOC_mod_display_name(mod_idx);
    if (font2d_covers_string(display))
        return std::string(display);

    // Fall back to ASCII-safe folder name if the running font cannot draw display_name.
    std::string folder = LOC_mod_name(mod_idx);
    for (char& c : folder) {
        if (static_cast<unsigned char>(c) >= ASCII_LIMIT)
            c = '?';
    }
    return folder;
}

// ---------------------------------------------------------------------------
// Pending-restart helpers
// ---------------------------------------------------------------------------

bool is_display_mode_dirty(void)
{
    return !s_ui.in_pause && (s_ui.staged_display_mode != s_ui.orig_display_mode);
}

bool is_fs_res_dirty(void)
{
    if (s_ui.in_pause
        || s_ui.staged_display_mode != SettingsDisplayMode::Fullscreen
        || s_ui.fs_resolutions.empty())
        return false;
    const int idx = std::clamp(s_ui.staged_fs_res_idx, 0,
        static_cast<int>(s_ui.fs_resolutions.size()) - 1);
    return idx != s_ui.orig_fs_res_idx;
}

bool is_win_res_dirty(void)
{
    if (s_ui.in_pause
        || s_ui.staged_display_mode != SettingsDisplayMode::Windowed
        || s_ui.win_resolutions.empty())
        return false;
    const int idx = std::clamp(s_ui.staged_win_res_idx, 0,
        static_cast<int>(s_ui.win_resolutions.size()) - 1);
    const SDL3_DisplaySize& cur = s_ui.win_resolutions[idx];
    return (cur.width != s_ui.orig_win_w) || (cur.height != s_ui.orig_win_h);
}

bool is_res_dirty(void)
{
    return is_fs_res_dirty() || is_win_res_dirty();
}

bool is_lang_dirty(void)
{
    return !s_ui.in_pause
        && g_feature_flags.ext_localization_mods
        && (s_ui.staged_lang_idx != s_ui.orig_lang_idx);
}

bool has_pending_restart(void)
{
    return is_display_mode_dirty() || is_res_dirty() || is_lang_dirty();
}

bool is_row_restart_only(RowId row)
{
    return row == RowId::DisplayMode
        || row == RowId::Resolution
        || row == RowId::Language;
}

bool is_row_dirty(RowId row)
{
    switch (row) {
    case RowId::DisplayMode:
        return is_display_mode_dirty();
    case RowId::Resolution:
        return is_res_dirty();
    case RowId::Language:
        return is_lang_dirty();
    default:
        return false;
    }
}

// Display modes exposed in the Video tab cycle order.
// Borderless (Live) is Windows-only; non-Windows platforms keep the 3-mode cycle.
constexpr SettingsDisplayMode k_display_modes[] = {
    SettingsDisplayMode::Borderless,
#ifdef _WIN32
    SettingsDisplayMode::BorderlessLive,
#endif
    SettingsDisplayMode::Fullscreen,
    SettingsDisplayMode::Windowed,
};
constexpr int k_display_mode_count = static_cast<int>(sizeof(k_display_modes) / sizeof(k_display_modes[0]));

bool is_borderless_mode(SettingsDisplayMode mode)
{
    return mode == SettingsDisplayMode::Borderless
        || mode == SettingsDisplayMode::BorderlessLive;
}

bool is_row_disabled(RowId row)
{
    if (s_ui.in_pause && is_row_restart_only(row))
        return true;
    if (row == RowId::Resolution
        && is_borderless_mode(s_ui.staged_display_mode))
        return true;
    if ((row == RowId::MouseSensitivity || row == RowId::MouseInvertY)
        && KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC)
        return true;
    return false;
}

bool row_is_action_row(RowId row)
{
    return row == RowId::KeyBindings || row == RowId::About;
}

// ---------------------------------------------------------------------------
// Tab & row metadata (every user-facing string goes through LOC_own)
// ---------------------------------------------------------------------------

const char* tab_label(SettingsTab tab)
{
    switch (tab) {
    case SettingsTab::Video:
        return LOC_own("Video");
    case SettingsTab::Graphics:
        return LOC_own("Graphics");
    case SettingsTab::Controls:
        return LOC_own("Controls");
    case SettingsTab::Audio:
        return LOC_own("Audio");
    case SettingsTab::Game:
        return LOC_own("Game");
    case SettingsTab::Count:
        break;
    }
    return "";
}

const char* row_label(RowId row)
{
    switch (row) {
    case RowId::DisplayMode:
        return LOC_own("Display Mode");
    case RowId::Resolution:
        return LOC_own("Resolution");
    case RowId::RenderScale:
        return LOC_own("Render Scale");
    case RowId::FieldOfView:
        return LOC_own("Field of View");
    case RowId::UltrawideUnlock:
        return LOC_own("Aspect Ratio Limit");
    case RowId::FpsLimit:
        return LOC_own("FPS Limit");
    case RowId::Vsync:
        return LOC_own("VSync");
    case RowId::Antialiasing:
        return LOC_own("Antialiasing (FXAA)");
    case RowId::CrtEffect:
        return LOC_own("CRT Effect");

    case RowId::DetailShadows:
        return LOC_own("Shadows");
    case RowId::DetailMoonReflection:
        return LOC_own("Moon Reflection");
    case RowId::DetailPeopleReflection:
        return LOC_own("People Reflection");
    case RowId::DetailPuddles:
        return LOC_own("Puddles");
    case RowId::DetailRain:
        return LOC_own("Rain");
    case RowId::DetailMist:
        return LOC_own("Mist");
    case RowId::DetailStars:
        return LOC_own("Stars");
    case RowId::DetailSkyline:
        return LOC_own("Skyline");
    case RowId::DetailDirt:
        return LOC_own("Dirt & Debris");
    case RowId::DetailCrinkles:
        return LOC_own("Wall Crinkles");
    case RowId::DetailFilter:
        return LOC_own("Texture Filtering");

    case RowId::ControlScheme:
        return LOC_own("Control Scheme");
    case RowId::KeyBindings:
        return LOC_own("Key Bindings...");
    case RowId::MouseSensitivity:
        return LOC_own("Mouse Sensitivity");
    case RowId::MouseInvertY:
        return LOC_own("Mouse Invert Y");
    case RowId::GamepadSensitivity:
        return LOC_own("Gamepad Sensitivity");
    case RowId::GamepadInvertY:
        return LOC_own("Gamepad Invert Y");
    case RowId::GamepadStickDeadzone:
        return LOC_own("Gamepad Stick Deadzone");
    case RowId::GamepadMenuDeadzone:
        return LOC_own("Gamepad Menu Deadzone");

    case RowId::AudioSfx:
        return LOC_own("SFX Volume");
    case RowId::AudioAmbient:
        return LOC_own("Ambient Volume");
    case RowId::AudioMusic:
        return LOC_own("Music Volume");

    case RowId::ScannerTracking:
        return LOC_own("Scanner Tracking");
    case RowId::IntroMovies:
        return LOC_own("Intro Movies");
    case RowId::Language:
        return LOC_own("Language");
    case RowId::About:
        return LOC_own("About...");
    }
    return "";
}

const char* about_link_label(int idx)
{
    switch (idx) {
    case 0:
        return LOC_own("GitHub");
    case 1:
        return LOC_own("Boosty");
    case 2:
        return LOC_own("YouTube");
    case 3:
        return LOC_own("OpenChaos (UltimaBeaR)");
    case 4:
        return LOC_own("Original Source (Mike Diskett)");
    default:
        return "";
    }
}

const char* about_link_hint(int idx)
{
    switch (idx) {
    case 0:
        return LOC_own("Source code, releases, and our other classic game projects.");
    case 1:
        return LOC_own("Support our game restoration work and follow devlogs.");
    case 2:
        return LOC_own("Videos, devlogs, and comparisons of our restorations.");
    case 3:
        return LOC_own("OpenChaos upstream engine modernization by UltimaBeaR.");
    case 4:
        return LOC_own("Original 1999 MuckyFoot Productions Urban Chaos source release.");
    default:
        return "";
    }
}

const char* row_hint(RowId row)
{
    if (s_ui.in_pause && is_row_restart_only(row))
        return LOC_own("Available in Main Menu only (requires restart).");

    if (row == RowId::Resolution
        && is_borderless_mode(s_ui.staged_display_mode))
        return LOC_own("Borderless uses desktop resolution (use Render Scale).");

    if ((row == RowId::MouseSensitivity || row == RowId::MouseInvertY)
        && KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC)
        return LOC_own("Modern control scheme only (Classic is keyboard-only).");

    switch (row) {
    case RowId::DisplayMode:
        if (s_ui.staged_display_mode == SettingsDisplayMode::BorderlessLive)
            return LOC_own("Borderless for screenshots & live capture. Applies on restart.");
        return LOC_own("Borderless, exclusive Fullscreen, or Windowed mode. Applies on restart.");
    case RowId::Resolution:
        if (s_ui.staged_display_mode == SettingsDisplayMode::Fullscreen)
            return LOC_own("Hardware display mode used in Fullscreen. Applies on restart.");
        return LOC_own("Window size used in Windowed mode. Applies on restart.");
    case RowId::RenderScale:
        return LOC_own("Internal 3D resolution scale (25%-100%). Applies live.");
    case RowId::FieldOfView:
        return LOC_own("Camera field of view multiplier (0.75x-1.40x, default 1.00x). Applies live.");
    case RowId::UltrawideUnlock:
        return LOC_own("Remove the 18:9 ultrawide aspect cap for wider monitors. Applies live.");
    case RowId::FpsLimit:
        return LOC_own("Frame rate cap (30-300 or Unlimited). Applies immediately.");
    case RowId::Vsync:
        return LOC_own("Synchronize frame presentation with display refresh rate.");
    case RowId::Antialiasing:
        return LOC_own("Post-process FXAA edge smoothing on the 3D scene.");
    case RowId::CrtEffect:
        return LOC_own("Retro CRT scanline and curvature post-processing filter.");

    case RowId::DetailShadows:
        return LOC_own("Dynamic shadows under characters and objects.");
    case RowId::DetailMoonReflection:
        return LOC_own("Moonlight reflection rendered on water surfaces.");
    case RowId::DetailPeopleReflection:
        return LOC_own("Character reflections rendered in puddles and water.");
    case RowId::DetailPuddles:
        return LOC_own("Reflective rain puddles on city streets.");
    case RowId::DetailRain:
        return LOC_own("Falling rain weather particles.");
    case RowId::DetailMist:
        return LOC_own("Atmospheric street mist and fog effects.");
    case RowId::DetailStars:
        return LOC_own("Night sky starfield.");
    case RowId::DetailSkyline:
        return LOC_own("Distant city skyline backdrop.");
    case RowId::DetailDirt:
        return LOC_own("Blowing leaves, papers, and street debris.");
    case RowId::DetailCrinkles:
        return LOC_own("3D geometric relief detail on building facades.");
    case RowId::DetailFilter:
        return LOC_own("Bilinear texture smoothing or sharp Nearest pixel filtering.");

    case RowId::ControlScheme:
        if (KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC)
            return LOC_own("Classic 1999 keyboard-only tank controls. Gamepad still uses Modern controls.");
        return LOC_own("Modern camera-relative WASD + mouse controls. Applies live.");
    case RowId::KeyBindings:
        if (KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC)
            return LOC_own("View and rebind Classic 1999 keyboard controls.");
        return LOC_own("View and rebind keyboard & mouse controls for the active scheme.");
    case RowId::MouseSensitivity:
        return LOC_own("Mouse camera orbit speed (0%-100%). Applies live.");
    case RowId::MouseInvertY:
        return LOC_own("Invert vertical mouse camera pitch.");
    case RowId::GamepadSensitivity:
        return LOC_own("Right-stick camera orbit speed (0%-100%). Applies live.");
    case RowId::GamepadInvertY:
        return LOC_own("Invert vertical right-stick camera pitch.");
    case RowId::GamepadStickDeadzone:
        return LOC_own("Gameplay analog stick deadzone (0%-50%). Increase to reduce drift.");
    case RowId::GamepadMenuDeadzone:
        return LOC_own("Menu navigation stick deadzone (10%-50%). Applies live.");

    case RowId::AudioSfx:
        return LOC_own("Sound effects volume (0%-100%). Updates live.");
    case RowId::AudioAmbient:
        return LOC_own("City ambience and weather volume (0%-100%). Updates live.");
    case RowId::AudioMusic:
        return LOC_own("Background music volume (0%-100%). Updates live.");

    case RowId::ScannerTracking:
        return LOC_own("Orient the HUD radar relative to the Camera or Character.");
    case RowId::IntroMovies:
        return LOC_own("Play intro and campaign movies automatically.");
    case RowId::Language:
        return LOC_own("Select language mod. Applies on restart.");
    case RowId::About:
        return LOC_own("Version info, project links, and credits.");
    }
    return "";
}

bool row_slider_fraction(RowId row, float* out_frac)
{
    if (!out_frac)
        return false;

    float fx = 0.0f, amb = 0.0f, mus = 0.0f;
    switch (row) {
    case RowId::RenderScale:
        *out_frac = (SETTINGS_get_render_scale() - SETTINGS_RENDER_SCALE_MIN)
            / (SETTINGS_RENDER_SCALE_MAX - SETTINGS_RENDER_SCALE_MIN);
        return true;
    case RowId::FieldOfView:
        *out_frac = (SETTINGS_get_fov_scale() - SETTINGS_FOV_MIN)
            / (SETTINGS_FOV_MAX - SETTINGS_FOV_MIN);
        return true;
    case RowId::MouseSensitivity:
        *out_frac = (SETTINGS_get_mouse_sensitivity() - SETTINGS_SENS_MIN)
            / (SETTINGS_SENS_MAX - SETTINGS_SENS_MIN);
        return true;
    case RowId::GamepadSensitivity:
        *out_frac = (SETTINGS_get_gamepad_sensitivity() - SETTINGS_SENS_MIN)
            / (SETTINGS_SENS_MAX - SETTINGS_SENS_MIN);
        return true;
    case RowId::GamepadStickDeadzone:
        *out_frac = (SETTINGS_get_gameplay_deadzone() - SETTINGS_GAMEPLAY_DZ_MIN)
            / (SETTINGS_GAMEPLAY_DZ_MAX - SETTINGS_GAMEPLAY_DZ_MIN);
        return true;
    case RowId::GamepadMenuDeadzone:
        *out_frac = (SETTINGS_get_menu_deadzone() - SETTINGS_MENU_DZ_MIN)
            / (SETTINGS_MENU_DZ_MAX - SETTINGS_MENU_DZ_MIN);
        return true;
    case RowId::AudioSfx:
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        *out_frac = fx;
        return true;
    case RowId::AudioAmbient:
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        *out_frac = amb;
        return true;
    case RowId::AudioMusic:
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        *out_frac = mus;
        return true;
    default:
        return false;
    }
}

bool row_is_boolean_toggle(RowId row)
{
    switch (row) {
    case RowId::UltrawideUnlock:
    case RowId::Vsync:
    case RowId::Antialiasing:
    case RowId::CrtEffect:
    case RowId::DetailShadows:
    case RowId::DetailMoonReflection:
    case RowId::DetailPeopleReflection:
    case RowId::DetailPuddles:
    case RowId::DetailRain:
    case RowId::DetailMist:
    case RowId::DetailStars:
    case RowId::DetailSkyline:
    case RowId::DetailDirt:
    case RowId::DetailCrinkles:
    case RowId::DetailFilter:
    case RowId::ControlScheme:
    case RowId::MouseInvertY:
    case RowId::GamepadInvertY:
    case RowId::ScannerTracking:
    case RowId::IntroMovies:
        return true;
    default:
        return false;
    }
}

std::string format_percent(float frac)
{
    const int pct = std::clamp(static_cast<int>(std::lround(frac * PERCENT_SCALE)), 0, PERCENT_ROUND_MAX);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d%%", pct);
    return std::string(buf);
}

std::string row_value_text(RowId row)
{
    const char* on_str = LOC_own("On");
    const char* off_str = LOC_own("Off");
    char buf[64];
    float fx = 0.0f, amb = 0.0f, mus = 0.0f;

    switch (row) {
    case RowId::DisplayMode:
        switch (s_ui.staged_display_mode) {
        case SettingsDisplayMode::Borderless:
            return LOC_own("Borderless");
        case SettingsDisplayMode::BorderlessLive:
            return LOC_own("Borderless (Live)");
        case SettingsDisplayMode::Fullscreen:
            return LOC_own("Fullscreen");
        case SettingsDisplayMode::Windowed:
            return LOC_own("Windowed");
        case SettingsDisplayMode::Count:
            break;
        }
        return LOC_own("Borderless");
    case RowId::Resolution: {
        if (is_borderless_mode(s_ui.staged_display_mode)) {
            return LOC_own("Native Desktop");
        }
        if (s_ui.staged_display_mode == SettingsDisplayMode::Fullscreen) {
            int w = s_ui.desktop_w > 0 ? s_ui.desktop_w : SETTINGS_MIN_WINDOW_W;
            int h = s_ui.desktop_h > 0 ? s_ui.desktop_h : SETTINGS_MIN_WINDOW_H;
            if (!s_ui.fs_resolutions.empty()) {
                const int idx = std::clamp(s_ui.staged_fs_res_idx, 0,
                    static_cast<int>(s_ui.fs_resolutions.size()) - 1);
                w = s_ui.fs_resolutions[idx].width;
                h = s_ui.fs_resolutions[idx].height;
            }
            std::snprintf(buf, sizeof(buf), "%d x %d", w, h);
            return std::string(buf);
        }
        int w = s_ui.orig_win_w;
        int h = s_ui.orig_win_h;
        if (!s_ui.win_resolutions.empty()) {
            const int idx = std::clamp(s_ui.staged_win_res_idx, 0,
                static_cast<int>(s_ui.win_resolutions.size()) - 1);
            w = s_ui.win_resolutions[idx].width;
            h = s_ui.win_resolutions[idx].height;
        }
        std::snprintf(buf, sizeof(buf), "%d x %d", w, h);
        return std::string(buf);
    }
    case RowId::RenderScale:
        return format_percent(SETTINGS_get_render_scale());
    case RowId::FieldOfView:
        std::snprintf(buf, sizeof(buf), "%.2fx", SETTINGS_get_fov_scale());
        return std::string(buf);
    case RowId::UltrawideUnlock:
        return SETTINGS_get_ultrawide_unlock() ? LOC_own("Unlocked") : LOC_own("18:9 Cap");
    case RowId::FpsLimit: {
        const int cap = SETTINGS_get_fps_cap();
        if (cap == 0)
            return LOC_own("Unlimited");
        std::snprintf(buf, sizeof(buf), "%d %s", cap, LOC_own("FPS"));
        return std::string(buf);
    }
    case RowId::Vsync:
        return SETTINGS_get_vsync() ? on_str : off_str;
    case RowId::Antialiasing:
        return SETTINGS_get_antialiasing() ? on_str : off_str;
    case RowId::CrtEffect:
        return SETTINGS_get_crt_effect() ? on_str : off_str;

    case RowId::DetailShadows:
        return SETTINGS_get_details().shadows ? on_str : off_str;
    case RowId::DetailMoonReflection:
        return SETTINGS_get_details().moon_reflection ? on_str : off_str;
    case RowId::DetailPeopleReflection:
        return SETTINGS_get_details().people_reflection ? on_str : off_str;
    case RowId::DetailPuddles:
        return SETTINGS_get_details().puddles ? on_str : off_str;
    case RowId::DetailRain:
        return SETTINGS_get_details().rain ? on_str : off_str;
    case RowId::DetailMist:
        return SETTINGS_get_details().mist ? on_str : off_str;
    case RowId::DetailStars:
        return SETTINGS_get_details().stars ? on_str : off_str;
    case RowId::DetailSkyline:
        return SETTINGS_get_details().skyline ? on_str : off_str;
    case RowId::DetailDirt:
        return SETTINGS_get_details().dirt ? on_str : off_str;
    case RowId::DetailCrinkles:
        return SETTINGS_get_details().crinkles ? on_str : off_str;
    case RowId::DetailFilter:
        return SETTINGS_get_details().filter ? LOC_own("Bilinear") : LOC_own("Nearest");

    case RowId::ControlScheme:
        return (KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC)
            ? LOC_own("Classic")
            : LOC_own("Modern");
    case RowId::KeyBindings:
        return LOC_own("Edit >");
    case RowId::MouseSensitivity:
        return format_percent(SETTINGS_get_mouse_sensitivity());
    case RowId::MouseInvertY:
        return SETTINGS_get_mouse_invert_y() ? on_str : off_str;
    case RowId::GamepadSensitivity:
        return format_percent(SETTINGS_get_gamepad_sensitivity());
    case RowId::GamepadInvertY:
        return SETTINGS_get_gamepad_invert_y() ? on_str : off_str;
    case RowId::GamepadStickDeadzone:
        return format_percent(SETTINGS_get_gameplay_deadzone());
    case RowId::GamepadMenuDeadzone:
        return format_percent(SETTINGS_get_menu_deadzone());

    case RowId::AudioSfx:
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        return format_percent(fx);
    case RowId::AudioAmbient:
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        return format_percent(amb);
    case RowId::AudioMusic:
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        return format_percent(mus);

    case RowId::ScannerTracking:
        return SETTINGS_get_scanner_follows() ? LOC_own("Character") : LOC_own("Camera");
    case RowId::IntroMovies:
        return SETTINGS_get_play_movie() ? on_str : off_str;
    case RowId::Language:
        if (!s_ui.languages.empty()) {
            const int idx = std::clamp(s_ui.staged_lang_idx, 0, static_cast<int>(s_ui.languages.size()) - 1);
            return s_ui.languages[idx].label;
        }
        return "English";
    case RowId::About:
        return LOC_own("Open >");
    }
    return "";
}

// ---------------------------------------------------------------------------
// State lifecycle & row mutations
// ---------------------------------------------------------------------------

void rebuild_tab_rows(void)
{
    s_ui.rows.clear();
    switch (static_cast<SettingsTab>(s_ui.tab_idx)) {
    case SettingsTab::Video:
        s_ui.rows = {
            RowId::DisplayMode,
            RowId::Resolution,
            RowId::RenderScale,
            RowId::FieldOfView,
            RowId::UltrawideUnlock,
            RowId::FpsLimit,
            RowId::Vsync,
            RowId::Antialiasing,
            RowId::CrtEffect
        };
        break;
    case SettingsTab::Graphics:
        s_ui.rows = {
            RowId::DetailShadows,
            RowId::DetailMoonReflection,
            RowId::DetailPeopleReflection,
            RowId::DetailPuddles,
            RowId::DetailRain,
            RowId::DetailMist,
            RowId::DetailStars,
            RowId::DetailSkyline,
            RowId::DetailDirt,
            RowId::DetailCrinkles,
            RowId::DetailFilter
        };
        break;
    case SettingsTab::Controls:
        s_ui.rows = {
            RowId::ControlScheme,
            RowId::KeyBindings,
            RowId::MouseSensitivity,
            RowId::MouseInvertY,
            RowId::GamepadSensitivity,
            RowId::GamepadInvertY,
            RowId::GamepadStickDeadzone,
            RowId::GamepadMenuDeadzone
        };
        break;
    case SettingsTab::Audio:
        s_ui.rows = {
            RowId::AudioSfx,
            RowId::AudioAmbient,
            RowId::AudioMusic
        };
        break;
    case SettingsTab::Game:
        s_ui.rows = {
            RowId::ScannerTracking,
            RowId::IntroMovies
        };
        if (g_feature_flags.ext_localization_mods)
            s_ui.rows.push_back(RowId::Language);
        s_ui.rows.push_back(RowId::About);
        break;
    case SettingsTab::Count:
        break;
    }

    s_ui.selected_row = 0;
    s_ui.scroll = 0;
    if (!has_pending_restart())
        s_ui.apply_bar_focused = false;
}

void clamp_scroll(void)
{
    const int n = static_cast<int>(s_ui.rows.size());
    if (n <= 0) {
        s_ui.selected_row = 0;
        s_ui.scroll = 0;
        return;
    }
    s_ui.selected_row = std::clamp(s_ui.selected_row, 0, n - 1);
    if (s_ui.selected_row < s_ui.scroll)
        s_ui.scroll = s_ui.selected_row;
    if (s_ui.selected_row >= s_ui.scroll + LIST_VISIBLE_ROWS)
        s_ui.scroll = s_ui.selected_row - LIST_VISIBLE_ROWS + 1;
    const int max_scroll = std::max(0, n - LIST_VISIBLE_ROWS);
    s_ui.scroll = std::clamp(s_ui.scroll, 0, max_scroll);
}

void open_settings(bool in_pause)
{
    s_ui.in_pause = in_pause;
    s_ui.tab_idx = static_cast<int>(SettingsTab::Video);
    s_ui.tab_bar_focused = false;
    s_ui.apply_bar_focused = false;
    s_ui.modal_open = false;
    s_ui.modal_selection = MODAL_OPTION_APPLY;
    s_ui.subview = SettingsSubView::None;
    s_ui.kb_rows.clear();
    s_ui.kb_selected = 0;
    s_ui.kb_scroll = 0;
    s_ui.kb_capturing = false;
    s_ui.kb_status_text.clear();
    s_ui.kb_status_until_ms = 0;
    s_ui.about_selected = 0;
    s_ui.about_status_text.clear();
    s_ui.about_status_until_ms = 0;
    s_ui.ar_up = {};
    s_ui.ar_down = {};
    s_ui.ar_left = {};
    s_ui.ar_right = {};

    // Load original display settings for staging (independent Fullscreen & Windowed resolutions).
    s_ui.orig_display_mode = SETTINGS_get_display_mode();
    s_ui.staged_display_mode = s_ui.orig_display_mode;

    SETTINGS_get_fullscreen_resolution(&s_ui.orig_fs_w, &s_ui.orig_fs_h);
    s_ui.desktop_w = 0;
    s_ui.desktop_h = 0;
    s_ui.fs_resolutions = SETTINGS_build_fullscreen_resolution_list(
        s_ui.orig_fs_w, s_ui.orig_fs_h, &s_ui.desktop_w, &s_ui.desktop_h);
    const int target_fs_w = (s_ui.orig_fs_w > 0 && s_ui.orig_fs_h > 0) ? s_ui.orig_fs_w : s_ui.desktop_w;
    const int target_fs_h = (s_ui.orig_fs_w > 0 && s_ui.orig_fs_h > 0) ? s_ui.orig_fs_h : s_ui.desktop_h;
    s_ui.orig_fs_res_idx = s_ui.fs_resolutions.empty()
        ? 0
        : static_cast<int>(s_ui.fs_resolutions.size()) - 1;
    for (int i = 0; i < static_cast<int>(s_ui.fs_resolutions.size()); ++i) {
        if (s_ui.fs_resolutions[i].width == target_fs_w
            && s_ui.fs_resolutions[i].height == target_fs_h) {
            s_ui.orig_fs_res_idx = i;
            break;
        }
    }
    s_ui.staged_fs_res_idx = s_ui.orig_fs_res_idx;

    SETTINGS_get_windowed_resolution(&s_ui.orig_win_w, &s_ui.orig_win_h);
    s_ui.win_resolutions = SETTINGS_build_windowed_resolution_list(s_ui.orig_win_w, s_ui.orig_win_h);
    s_ui.orig_win_res_idx = 0;
    for (int i = 0; i < static_cast<int>(s_ui.win_resolutions.size()); ++i) {
        if (s_ui.win_resolutions[i].width == s_ui.orig_win_w
            && s_ui.win_resolutions[i].height == s_ui.orig_win_h) {
            s_ui.orig_win_res_idx = i;
            break;
        }
    }
    s_ui.staged_win_res_idx = s_ui.orig_win_res_idx;

    // Load available language choices when localization mods are enabled.
    s_ui.languages.clear();
    // English is always listed under its own name so it stays readable in any mod.
    s_ui.languages.push_back({ "", "English" });
    s_ui.orig_lang_idx = 0;
    if (g_feature_flags.ext_localization_mods) {
        const int mods = LOC_mod_count();
        const char* active = LOC_active_mod();
        for (int i = 0; i < mods; ++i) {
            const char* folder = LOC_mod_name(i);
            s_ui.languages.push_back({ folder ? folder : "", safe_mod_label(i) });
            if (active && active[0] && folder && same_ascii_ci(folder, active))
                s_ui.orig_lang_idx = i + 1;
        }
    }
    s_ui.staged_lang_idx = s_ui.orig_lang_idx;

    rebuild_tab_rows();
}

void switch_tab(int delta)
{
    constexpr int num_tabs = static_cast<int>(SettingsTab::Count);
    s_ui.tab_idx = (s_ui.tab_idx + delta + num_tabs) % num_tabs;
    rebuild_tab_rows();
    MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
}

// Adjusts the given setting in direction `dir` (-1 or +1). Returns true if the
// value actually changed.
bool adjust_row_value(RowId row, int dir)
{
    if (dir == 0 || is_row_disabled(row))
        return false;

    float fx = 0.0f, amb = 0.0f, mus = 0.0f;
    switch (row) {
    case RowId::DisplayMode: {
        int cur_idx = 0;
        for (int i = 0; i < k_display_mode_count; ++i) {
            if (k_display_modes[i] == s_ui.staged_display_mode) {
                cur_idx = i;
                break;
            }
        }
        const int next_idx = (cur_idx + dir + k_display_mode_count) % k_display_mode_count;
        s_ui.staged_display_mode = k_display_modes[next_idx];
        if (!has_pending_restart())
            s_ui.apply_bar_focused = false;
        return true;
    }

    case RowId::Resolution: {
        if (s_ui.staged_display_mode == SettingsDisplayMode::Fullscreen) {
            const int count = static_cast<int>(s_ui.fs_resolutions.size());
            if (count <= 1)
                return false;
            const int next = std::clamp(s_ui.staged_fs_res_idx + dir, 0, count - 1);
            if (next == s_ui.staged_fs_res_idx)
                return false;
            s_ui.staged_fs_res_idx = next;
            if (!has_pending_restart())
                s_ui.apply_bar_focused = false;
            return true;
        }
        if (s_ui.staged_display_mode == SettingsDisplayMode::Windowed) {
            const int count = static_cast<int>(s_ui.win_resolutions.size());
            if (count <= 1)
                return false;
            const int next = std::clamp(s_ui.staged_win_res_idx + dir, 0, count - 1);
            if (next == s_ui.staged_win_res_idx)
                return false;
            s_ui.staged_win_res_idx = next;
            if (!has_pending_restart())
                s_ui.apply_bar_focused = false;
            return true;
        }
        return false;
    }

    case RowId::RenderScale: {
        const float cur = SETTINGS_get_render_scale();
        const float next = SETTINGS_step_float(cur, dir,
            SETTINGS_RENDER_SCALE_STEP, SETTINGS_RENDER_SCALE_MIN, SETTINGS_RENDER_SCALE_MAX);
        if (next == cur)
            return false;
        SETTINGS_set_render_scale(next);
        return true;
    }

    case RowId::FieldOfView: {
        const float cur = SETTINGS_get_fov_scale();
        const float next = SETTINGS_step_float(cur, dir,
            SETTINGS_FOV_STEP, SETTINGS_FOV_MIN, SETTINGS_FOV_MAX);
        if (next == cur)
            return false;
        SETTINGS_set_fov_scale(next);
        return true;
    }

    case RowId::UltrawideUnlock:
        SETTINGS_set_ultrawide_unlock(!SETTINGS_get_ultrawide_unlock());
        return true;

    case RowId::FpsLimit: {
        const int cur = SETTINGS_get_fps_cap();
        const int next = SETTINGS_step_fps_cap(cur, dir);
        if (next == cur)
            return false;
        SETTINGS_set_fps_cap(next);
        return true;
    }

    case RowId::Vsync:
        SETTINGS_set_vsync(!SETTINGS_get_vsync());
        return true;

    case RowId::Antialiasing:
        SETTINGS_set_antialiasing(!SETTINGS_get_antialiasing());
        return true;

    case RowId::CrtEffect:
        SETTINGS_set_crt_effect(!SETTINGS_get_crt_effect());
        return true;

    case RowId::DetailShadows: {
        SettingsDetails d = SETTINGS_get_details();
        d.shadows = !d.shadows;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailMoonReflection: {
        SettingsDetails d = SETTINGS_get_details();
        d.moon_reflection = !d.moon_reflection;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailPeopleReflection: {
        SettingsDetails d = SETTINGS_get_details();
        d.people_reflection = !d.people_reflection;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailPuddles: {
        SettingsDetails d = SETTINGS_get_details();
        d.puddles = !d.puddles;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailRain: {
        SettingsDetails d = SETTINGS_get_details();
        d.rain = !d.rain;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailMist: {
        SettingsDetails d = SETTINGS_get_details();
        d.mist = !d.mist;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailStars: {
        SettingsDetails d = SETTINGS_get_details();
        d.stars = !d.stars;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailSkyline: {
        SettingsDetails d = SETTINGS_get_details();
        d.skyline = !d.skyline;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailDirt: {
        SettingsDetails d = SETTINGS_get_details();
        d.dirt = !d.dirt;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailCrinkles: {
        SettingsDetails d = SETTINGS_get_details();
        d.crinkles = !d.crinkles;
        SETTINGS_set_details(d);
        return true;
    }
    case RowId::DetailFilter: {
        SettingsDetails d = SETTINGS_get_details();
        d.filter = !d.filter;
        SETTINGS_set_details(d);
        return true;
    }

    case RowId::ControlScheme: {
        const ControlScheme next = (KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC)
            ? CONTROL_SCHEME_MODERN
            : CONTROL_SCHEME_CLASSIC;
        KEYBINDS_set_scheme(next);
        return true;
    }

    case RowId::KeyBindings:
    case RowId::About:
        return false;

    case RowId::MouseSensitivity: {
        const float cur = SETTINGS_get_mouse_sensitivity();
        const float next = SETTINGS_step_float(cur, dir,
            SETTINGS_SENS_STEP, SETTINGS_SENS_MIN, SETTINGS_SENS_MAX);
        if (next == cur)
            return false;
        SETTINGS_set_mouse_sensitivity(next);
        return true;
    }
    case RowId::MouseInvertY:
        SETTINGS_set_mouse_invert_y(!SETTINGS_get_mouse_invert_y());
        return true;

    case RowId::GamepadSensitivity: {
        const float cur = SETTINGS_get_gamepad_sensitivity();
        const float next = SETTINGS_step_float(cur, dir,
            SETTINGS_SENS_STEP, SETTINGS_SENS_MIN, SETTINGS_SENS_MAX);
        if (next == cur)
            return false;
        SETTINGS_set_gamepad_sensitivity(next);
        return true;
    }
    case RowId::GamepadInvertY:
        SETTINGS_set_gamepad_invert_y(!SETTINGS_get_gamepad_invert_y());
        return true;

    case RowId::GamepadStickDeadzone: {
        const float cur = SETTINGS_get_gameplay_deadzone();
        const float next = SETTINGS_step_float(cur, dir,
            SETTINGS_GAMEPLAY_DZ_STEP, SETTINGS_GAMEPLAY_DZ_MIN, SETTINGS_GAMEPLAY_DZ_MAX);
        if (next == cur)
            return false;
        SETTINGS_set_gameplay_deadzone(next);
        return true;
    }
    case RowId::GamepadMenuDeadzone: {
        const float cur = SETTINGS_get_menu_deadzone();
        const float next = SETTINGS_step_float(cur, dir,
            SETTINGS_MENU_DZ_STEP, SETTINGS_MENU_DZ_MIN, SETTINGS_MENU_DZ_MAX);
        if (next == cur)
            return false;
        SETTINGS_set_menu_deadzone(next);
        return true;
    }

    case RowId::AudioSfx: {
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        const float next = SETTINGS_step_float(fx, dir,
            SETTINGS_VOL_STEP, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);
        if (next == fx)
            return false;
        SETTINGS_set_audio_volumes(next, amb, mus);
        return true;
    }
    case RowId::AudioAmbient: {
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        const float next = SETTINGS_step_float(amb, dir,
            SETTINGS_VOL_STEP, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);
        if (next == amb)
            return false;
        SETTINGS_set_audio_volumes(fx, next, mus);
        return true;
    }
    case RowId::AudioMusic: {
        SETTINGS_get_audio_volumes(&fx, &amb, &mus);
        const float next = SETTINGS_step_float(mus, dir,
            SETTINGS_VOL_STEP, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);
        if (next == mus)
            return false;
        SETTINGS_set_audio_volumes(fx, amb, next);
        return true;
    }

    case RowId::ScannerTracking:
        SETTINGS_set_scanner_follows(!SETTINGS_get_scanner_follows());
        return true;

    case RowId::IntroMovies:
        SETTINGS_set_play_movie(!SETTINGS_get_play_movie());
        return true;

    case RowId::Language: {
        const int count = static_cast<int>(s_ui.languages.size());
        if (count <= 1)
            return false;
        s_ui.staged_lang_idx = (s_ui.staged_lang_idx + dir + count) % count;
        if (!has_pending_restart())
            s_ui.apply_bar_focused = false;
        return true;
    }
    }
    return false;
}

void play_row_change_sound(RowId row)
{
    if (row == RowId::AudioSfx) {
        MFX_play_stereo(1, S_TRAFFIC_CONE, MFX_REPLACE);
    } else {
        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
    }
}

void commit_staged_and_restart(UBYTE* out_res)
{
    const bool mode_dirty = is_display_mode_dirty();
    const bool fs_res_dirty = is_fs_res_dirty();
    const bool win_res_dirty = is_win_res_dirty();
    const bool lang_dirty = is_lang_dirty();

    if (mode_dirty || fs_res_dirty || win_res_dirty) {
        int fs_w = s_ui.orig_fs_w;
        int fs_h = s_ui.orig_fs_h;
        if (fs_res_dirty && !s_ui.fs_resolutions.empty()) {
            const int idx = std::clamp(s_ui.staged_fs_res_idx, 0,
                static_cast<int>(s_ui.fs_resolutions.size()) - 1);
            fs_w = s_ui.fs_resolutions[idx].width;
            fs_h = s_ui.fs_resolutions[idx].height;
        }
        int win_w = s_ui.orig_win_w;
        int win_h = s_ui.orig_win_h;
        if (win_res_dirty && !s_ui.win_resolutions.empty()) {
            const int idx = std::clamp(s_ui.staged_win_res_idx, 0,
                static_cast<int>(s_ui.win_resolutions.size()) - 1);
            win_w = s_ui.win_resolutions[idx].width;
            win_h = s_ui.win_resolutions[idx].height;
        }
        SETTINGS_save_display_restart_settings(
            s_ui.staged_display_mode, mode_dirty,
            fs_w, fs_h, fs_res_dirty,
            win_w, win_h, win_res_dirty);
    }

    if (lang_dirty && !s_ui.languages.empty()) {
        const int idx = std::clamp(s_ui.staged_lang_idx, 0, static_cast<int>(s_ui.languages.size()) - 1);
        SETTINGS_save_language_setting(s_ui.languages[idx].folder.c_str());
    }

    MFX_play_stereo(0, S_MENU_CLICK_END, MFX_REPLACE);
    FRONTEND_stop_xition();
    SETTINGS_request_restart();
    if (out_res)
        *out_res = static_cast<UBYTE>(FE_NO_REALLY_QUIT);
}

void exit_frontend_settings(void)
{
    if (fade_mode != FE_FADE_OUT_BACK)
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
    menu_mode_queued = menu_state.stackpos ? FE_BACK : FE_MAINMENU;
    fade_mode = FE_FADE_OUT_BACK;
    FRONTEND_kibble_flurry();
}

void open_keybinds_subview(void);
void open_about_subview(void);

// Shared navigation & editing handler used by both Frontend and Pause.
// `out_res` is non-null only in Frontend mode (for Apply & Restart).
void handle_common_nav(bool nav_up, bool nav_dn, bool nav_lt, bool nav_rt,
    bool tab_prev, bool tab_next,
    bool page_up, bool page_dn, bool home_key, bool end_key,
    bool confirm, UBYTE* out_res)
{
    // Direct tab switching anytime (Q/E or LB/RB).
    if (tab_prev && !tab_next) {
        switch_tab(-1);
        return;
    }
    if (tab_next && !tab_prev) {
        switch_tab(+1);
        return;
    }

    const int n = static_cast<int>(s_ui.rows.size());
    const bool pending = has_pending_restart();
    if (!pending)
        s_ui.apply_bar_focused = false;

    // Tab bar focus: Left/Right switches tabs, Down/Confirm enters list, Up wraps to bottom.
    if (s_ui.tab_bar_focused) {
        if (nav_lt) {
            switch_tab(-1);
            return;
        }
        if (nav_rt) {
            switch_tab(+1);
            return;
        }
        if (nav_dn || confirm || home_key || page_up) {
            if (n > 0) {
                s_ui.tab_bar_focused = false;
                s_ui.selected_row = 0;
                clamp_scroll();
                MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            }
            return;
        }
        if (nav_up || end_key || page_dn) {
            s_ui.tab_bar_focused = false;
            if (pending && nav_up) {
                s_ui.apply_bar_focused = true;
            } else if (n > 0) {
                s_ui.selected_row = n - 1;
                clamp_scroll();
            }
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            return;
        }
        return;
    }

    // Apply & Restart bar focus (Main Menu only when pending changes exist).
    if (s_ui.apply_bar_focused) {
        if (confirm && !s_ui.in_pause) {
            commit_staged_and_restart(out_res);
            return;
        }
        if (nav_up) {
            s_ui.apply_bar_focused = false;
            if (n > 0) {
                s_ui.selected_row = n - 1;
                clamp_scroll();
            } else {
                s_ui.tab_bar_focused = true;
            }
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            return;
        }
        if (nav_dn) {
            s_ui.apply_bar_focused = false;
            s_ui.tab_bar_focused = true;
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            return;
        }
        return;
    }

    if (n <= 0)
        return;

    // Vertical list navigation.
    if (home_key) {
        if (s_ui.selected_row != 0) {
            s_ui.selected_row = 0;
            clamp_scroll();
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        }
        return;
    }
    if (end_key) {
        if (s_ui.selected_row != n - 1) {
            s_ui.selected_row = n - 1;
            clamp_scroll();
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        }
        return;
    }
    if (page_up) {
        const int next = std::max(0, s_ui.selected_row - LIST_VISIBLE_ROWS);
        if (next != s_ui.selected_row) {
            s_ui.selected_row = next;
            clamp_scroll();
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        }
        return;
    }
    if (page_dn) {
        const int next = std::min(n - 1, s_ui.selected_row + LIST_VISIBLE_ROWS);
        if (next != s_ui.selected_row) {
            s_ui.selected_row = next;
            clamp_scroll();
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        }
        return;
    }
    if (nav_up) {
        if (s_ui.selected_row > 0) {
            s_ui.selected_row--;
            clamp_scroll();
        } else {
            s_ui.tab_bar_focused = true;
        }
        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        return;
    }
    if (nav_dn) {
        if (s_ui.selected_row + 1 < n) {
            s_ui.selected_row++;
            clamp_scroll();
        } else if (pending) {
            s_ui.apply_bar_focused = true;
        } else {
            s_ui.tab_bar_focused = true;
        }
        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        return;
    }

    // Horizontal value adjustment on the focused row.
    const RowId cur_row = s_ui.rows[s_ui.selected_row];
    if (nav_lt) {
        if (adjust_row_value(cur_row, -1))
            play_row_change_sound(cur_row);
        return;
    }
    if (nav_rt) {
        if (adjust_row_value(cur_row, +1))
            play_row_change_sound(cur_row);
        return;
    }

    // Confirm on a focused row:
    // - On an action row (Key Bindings..., About...) -> open its sub-view.
    // - On a dirty restart-required row in Main Menu -> open Apply & Restart modal.
    // - On an enabled boolean toggle -> toggle its value.
    if (confirm) {
        if (!is_row_disabled(cur_row)) {
            if (cur_row == RowId::KeyBindings) {
                open_keybinds_subview();
                return;
            }
            if (cur_row == RowId::About) {
                open_about_subview();
                return;
            }
        }
        if (!s_ui.in_pause && is_row_dirty(cur_row)) {
            s_ui.modal_open = true;
            s_ui.modal_selection = MODAL_OPTION_APPLY;
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            return;
        }
        if (!is_row_disabled(cur_row) && row_is_boolean_toggle(cur_row)) {
            if (adjust_row_value(cur_row, +1))
                play_row_change_sound(cur_row);
            return;
        }
        if (!s_ui.in_pause && is_row_restart_only(cur_row) && has_pending_restart()) {
            s_ui.modal_open = true;
            s_ui.modal_selection = MODAL_OPTION_APPLY;
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// Key Bindings & About sub-view helpers
// ---------------------------------------------------------------------------

void set_kb_status(const std::string& msg)
{
    s_ui.kb_status_text = msg;
    s_ui.kb_status_until_ms = sdl3_get_ticks() + STATUS_FEEDBACK_DURATION_MS;
}

bool kb_status_active(void)
{
    return !s_ui.kb_status_text.empty() && sdl3_get_ticks() < s_ui.kb_status_until_ms;
}

void set_about_status(const std::string& msg)
{
    s_ui.about_status_text = msg;
    s_ui.about_status_until_ms = sdl3_get_ticks() + STATUS_FEEDBACK_DURATION_MS;
}

bool about_status_active(void)
{
    return !s_ui.about_status_text.empty() && sdl3_get_ticks() < s_ui.about_status_until_ms;
}

bool kb_row_selectable(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(s_ui.kb_rows.size()))
        return false;
    return s_ui.kb_rows[idx].kind != KeybindRowKind::Section;
}

void kb_clamp_scroll(void)
{
    const int n = static_cast<int>(s_ui.kb_rows.size());
    if (n <= 0) {
        s_ui.kb_selected = 0;
        s_ui.kb_scroll = 0;
        return;
    }

    s_ui.kb_selected = std::clamp(s_ui.kb_selected, 0, n - 1);
    if (!kb_row_selectable(s_ui.kb_selected)) {
        for (int i = s_ui.kb_selected; i < n; ++i) {
            if (kb_row_selectable(i)) {
                s_ui.kb_selected = i;
                break;
            }
        }
    }

    // Keep the section header immediately above the selected row visible when scrolling up.
    int desired_top = s_ui.kb_selected;
    if (s_ui.kb_selected > 0 && s_ui.kb_rows[s_ui.kb_selected - 1].kind == KeybindRowKind::Section)
        desired_top = s_ui.kb_selected - 1;

    if (desired_top < s_ui.kb_scroll)
        s_ui.kb_scroll = desired_top;
    if (s_ui.kb_selected >= s_ui.kb_scroll + KB_LIST_VISIBLE_ROWS)
        s_ui.kb_scroll = s_ui.kb_selected - KB_LIST_VISIBLE_ROWS + 1;

    const int max_scroll = std::max(0, n - KB_LIST_VISIBLE_ROWS);
    s_ui.kb_scroll = std::clamp(s_ui.kb_scroll, 0, max_scroll);
}

void rebuild_keybinds_rows(void)
{
    s_ui.kb_rows.clear();
    if (KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC) {
        s_ui.kb_rows.push_back({ KeybindRowKind::Section, KEYBIND_SEC_CLASSIC_CORE });
        for (int i = 0; i < KB_CLS_COUNT; ++i) {
            const KeybindActionInfo& info = KEYBINDS_classic_info(static_cast<ClassicAction>(i));
            if (info.section == KEYBIND_SEC_CLASSIC_CORE)
                s_ui.kb_rows.push_back({ KeybindRowKind::Action, i });
        }
        s_ui.kb_rows.push_back({ KeybindRowKind::Section, KEYBIND_SEC_CLASSIC_CAMERA });
        for (int i = 0; i < KB_CLS_COUNT; ++i) {
            const KeybindActionInfo& info = KEYBINDS_classic_info(static_cast<ClassicAction>(i));
            if (info.section == KEYBIND_SEC_CLASSIC_CAMERA)
                s_ui.kb_rows.push_back({ KeybindRowKind::Action, i });
        }
    } else {
        s_ui.kb_rows.push_back({ KeybindRowKind::Section, KEYBIND_SEC_MODERN_FOOT });
        for (int i = 0; i < KB_MOD_COUNT; ++i) {
            const KeybindActionInfo& info = KEYBINDS_modern_info(static_cast<ModernAction>(i));
            if (info.section == KEYBIND_SEC_MODERN_FOOT)
                s_ui.kb_rows.push_back({ KeybindRowKind::Action, i });
        }
        s_ui.kb_rows.push_back({ KeybindRowKind::Section, KEYBIND_SEC_MODERN_CAR });
        for (int i = 0; i < KB_MOD_COUNT; ++i) {
            const KeybindActionInfo& info = KEYBINDS_modern_info(static_cast<ModernAction>(i));
            if (info.section == KEYBIND_SEC_MODERN_CAR)
                s_ui.kb_rows.push_back({ KeybindRowKind::Action, i });
        }
    }
    s_ui.kb_rows.push_back({ KeybindRowKind::ResetDefaults, 0 });

    s_ui.kb_selected = 0;
    s_ui.kb_scroll = 0;
    kb_clamp_scroll();
}

void open_keybinds_subview(void)
{
    s_ui.subview = SettingsSubView::KeyBindings;
    s_ui.kb_capturing = false;
    s_ui.kb_status_text.clear();
    s_ui.kb_status_until_ms = 0;
    rebuild_keybinds_rows();
    MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
}

void open_about_subview(void)
{
    s_ui.subview = SettingsSubView::About;
    s_ui.about_selected = 0;
    s_ui.about_status_text.clear();
    s_ui.about_status_until_ms = 0;
    MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
}

void reset_pause_nav_repeat(void)
{
    s_ui.ar_up = {};
    s_ui.ar_down = {};
    s_ui.ar_left = {};
    s_ui.ar_right = {};
}

void enter_keybind_capture(void)
{
    s_ui.kb_capturing = true;
    s_ui.kb_status_text.clear();
    s_ui.kb_status_until_ms = 0;
    // Drain currently held/pending inputs so the Confirm press that opened
    // capture cannot trigger an immediate rebind on the next frame.
    input_consume_all_held_until_released();
    input_last_key_consume();
    reset_pause_nav_repeat();
    MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
}

void exit_keybind_capture(void)
{
    s_ui.kb_capturing = false;
    // Drain all held & pending inputs so the bound key/mouse button or Esc
    // never leaks into menu navigation, confirm, pause-cancel, or gameplay.
    input_consume_all_held_until_released();
    input_last_key_consume();
    reset_pause_nav_repeat();
}

void commit_captured_bind(KbmBind bind)
{
    if (s_ui.kb_selected < 0 || s_ui.kb_selected >= static_cast<int>(s_ui.kb_rows.size())
        || s_ui.kb_rows[s_ui.kb_selected].kind != KeybindRowKind::Action) {
        exit_keybind_capture();
        return;
    }

    const int action_idx = s_ui.kb_rows[s_ui.kb_selected].value;
    if (KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC) {
        ClassicAction swapped = KB_CLS_COUNT;
        const bool ok = KEYBINDS_set_classic(static_cast<ClassicAction>(action_idx), bind, &swapped);
        if (!ok) {
            if (bind.kind == KBM_BIND_KEY)
                input_key_consume(bind.code);
            else if (bind.kind == KBM_BIND_MBTN)
                input_mouse_btn_consume(bind.code);
            input_last_key_consume();
            set_kb_status(LOC_own("Key cannot be bound."));
            MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
            return;
        }
        if (swapped != KB_CLS_COUNT) {
            set_kb_status(std::string(LOC_own("Swapped with")) + ": " + KEYBINDS_classic_label(swapped));
        } else {
            s_ui.kb_status_text.clear();
            s_ui.kb_status_until_ms = 0;
        }
    } else {
        ModernAction swapped = KB_MOD_COUNT;
        const bool ok = KEYBINDS_set_modern(static_cast<ModernAction>(action_idx), bind, &swapped);
        if (!ok) {
            if (bind.kind == KBM_BIND_KEY)
                input_key_consume(bind.code);
            else if (bind.kind == KBM_BIND_MBTN)
                input_mouse_btn_consume(bind.code);
            input_last_key_consume();
            set_kb_status(LOC_own("Key cannot be bound."));
            MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
            return;
        }
        if (swapped != KB_MOD_COUNT) {
            set_kb_status(std::string(LOC_own("Swapped with")) + ": " + KEYBINDS_modern_label(swapped));
        } else {
            s_ui.kb_status_text.clear();
            s_ui.kb_status_until_ms = 0;
        }
    }

    exit_keybind_capture();
    MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
}

void process_keybind_capture(void)
{
    // Escape or Gamepad Cancel aborts capture without modifying the binding.
    if (input_key_just_pressed(KKEY_ESCAPE) || input_btn_just_pressed(ACT_MENU_CANCEL_GBTN)) {
        exit_keybind_capture();
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        return;
    }

    // F1 is permanently reserved (debug modifier / legend).
    if (input_key_just_pressed(KKEY_F1)) {
        input_key_consume(KKEY_F1);
        input_last_key_consume();
        set_kb_status(LOC_own("F1 is reserved and cannot be bound."));
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        return;
    }

    // Scan keyboard scancodes (1..255).
    for (int sc = KB_CAPTURE_SCANCODE_MIN; sc <= KB_CAPTURE_SCANCODE_MAX; ++sc) {
        if (sc == KKEY_ESCAPE || sc == KKEY_F1)
            continue;
        if (input_key_just_pressed(sc)) {
            commit_captured_bind(KBM_key(sc));
            return;
        }
    }

    // Scan mouse buttons (0..INPUT_MBTN_COUNT-1): accepted in Modern, rejected in Classic.
    for (int btn = 0; btn < INPUT_MBTN_COUNT; ++btn) {
        if (input_mouse_btn_just_pressed(btn)) {
            if (KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC) {
                input_mouse_btn_consume(btn);
                set_kb_status(LOC_own("Keyboard only in Classic mode."));
                MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
                return;
            }
            commit_captured_bind(KBM_mbtn(btn));
            return;
        }
    }
}

void kb_move_selection(int dir)
{
    const int n = static_cast<int>(s_ui.kb_rows.size());
    if (n <= 0 || dir == 0)
        return;

    int idx = s_ui.kb_selected + dir;
    while (idx >= 0 && idx < n && !kb_row_selectable(idx))
        idx += dir;

    if (idx >= 0 && idx < n && idx != s_ui.kb_selected) {
        s_ui.kb_selected = idx;
        kb_clamp_scroll();
        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
    }
}

void kb_jump_selection(int target, int fallback_dir)
{
    const int n = static_cast<int>(s_ui.kb_rows.size());
    if (n <= 0)
        return;

    int idx = std::clamp(target, 0, n - 1);
    while (idx >= 0 && idx < n && !kb_row_selectable(idx))
        idx += fallback_dir;
    if (idx < 0 || idx >= n) {
        idx = std::clamp(target, 0, n - 1);
        while (idx >= 0 && idx < n && !kb_row_selectable(idx))
            idx -= fallback_dir;
    }

    if (idx >= 0 && idx < n && idx != s_ui.kb_selected) {
        s_ui.kb_selected = idx;
        kb_clamp_scroll();
        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
    }
}

void handle_keybinds_nav(bool nav_up, bool nav_dn,
    bool page_up, bool page_dn, bool home_key, bool end_key,
    bool confirm, bool cancel)
{
    if (cancel) {
        s_ui.subview = SettingsSubView::None;
        s_ui.kb_capturing = false;
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        return;
    }

    const int n = static_cast<int>(s_ui.kb_rows.size());
    if (n <= 0)
        return;

    if (home_key) {
        kb_jump_selection(0, +1);
        return;
    }
    if (end_key) {
        kb_jump_selection(n - 1, -1);
        return;
    }
    if (page_up) {
        kb_jump_selection(s_ui.kb_selected - KB_LIST_VISIBLE_ROWS, -1);
        return;
    }
    if (page_dn) {
        kb_jump_selection(s_ui.kb_selected + KB_LIST_VISIBLE_ROWS, +1);
        return;
    }
    if (nav_up) {
        kb_move_selection(-1);
        return;
    }
    if (nav_dn) {
        kb_move_selection(+1);
        return;
    }

    if (confirm && kb_row_selectable(s_ui.kb_selected)) {
        const KeybindRow& row = s_ui.kb_rows[s_ui.kb_selected];
        if (row.kind == KeybindRowKind::Action) {
            enter_keybind_capture();
        } else if (row.kind == KeybindRowKind::ResetDefaults) {
            KEYBINDS_reset_active_scheme();
            set_kb_status(LOC_own("Bindings reset to defaults."));
            MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        }
    }
}

void handle_about_nav(bool nav_up, bool nav_dn,
    bool home_key, bool end_key, bool confirm, bool cancel)
{
    if (cancel) {
        s_ui.subview = SettingsSubView::None;
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        return;
    }

    if (home_key) {
        if (s_ui.about_selected != 0) {
            s_ui.about_selected = 0;
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        }
        return;
    }
    if (end_key) {
        if (s_ui.about_selected != ABOUT_TOTAL_LINK_COUNT - 1) {
            s_ui.about_selected = ABOUT_TOTAL_LINK_COUNT - 1;
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        }
        return;
    }
    if (nav_up) {
        s_ui.about_selected = (s_ui.about_selected - 1 + ABOUT_TOTAL_LINK_COUNT) % ABOUT_TOTAL_LINK_COUNT;
        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        return;
    }
    if (nav_dn) {
        s_ui.about_selected = (s_ui.about_selected + 1) % ABOUT_TOTAL_LINK_COUNT;
        MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        return;
    }
    if (confirm) {
        const int idx = std::clamp(s_ui.about_selected, 0, ABOUT_TOTAL_LINK_COUNT - 1);
        const bool opened = sdl3_open_url(k_about_links[idx].url);
        set_about_status(opened ? LOC_own("Opened in browser") : LOC_own("Could not open browser"));
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
    }
}

float draw_gamepad_glyph_id(const char* id, float x, float y, float line_height, UBYTE alpha)
{
    if (!id || !id[0])
        return 0.0f;
    const InputGlyph* g = input_glyph_find(id, static_cast<unsigned long>(std::strlen(id)));
    if (!g)
        return 0.0f;
    return input_glyph_draw_cell(g->dev, g->col, g->row, x, y, line_height, alpha);
}

void render_keybinds_subview(float alpha_factor, bool in_pause)
{
    PolyPage::UIModeScope _ui_scope(ui_coords::UIAnchor::CENTER_CENTER);

    const SWORD text_fade = static_cast<SWORD>(std::clamp(
        static_cast<int>((1.0f - alpha_factor) * MAX_BYTE_F), 0, MAX_BYTE_I));
    const UBYTE glyph_alpha = static_cast<UBYTE>(std::clamp(
        static_cast<int>(std::lround(alpha_factor * static_cast<float>(INPUT_GLYPH_ALPHA_OPAQUE))),
        0, static_cast<int>(INPUT_GLYPH_ALPHA_OPAQUE)));
    const ULONG bg_panel = in_pause ? BG_PANEL_PAUSE : BG_PANEL_FE;
    const ULONG bg_detail = in_pause ? BG_DETAIL_PAUSE : BG_DETAIL_FE;
    const bool is_classic = (KEYBINDS_get_scheme() == CONTROL_SCHEME_CLASSIC);

    const int n = static_cast<int>(s_ui.kb_rows.size());
    const bool scrollable = (n > KB_LIST_VISIBLE_ROWS);
    const float row_hl_right_x = scrollable ? ROW_HL_RIGHT_SCROLL_X : (BOX_X2 - BOX_PAD_X);
    kb_clamp_scroll();

    // ---- Pass 1: Panels, column header strip, rows, pills, scrollbar ------
    PANEL_draw_quad(BOX_X1, TABS_Y1, BOX_X2, TABS_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_panel, alpha_factor));
    PANEL_draw_quad(BOX_X1, LIST_Y1, BOX_X2, LIST_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_panel, alpha_factor));
    PANEL_draw_quad(BOX_X1, INFO_Y1, BOX_X2, INFO_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_detail, alpha_factor));

    PANEL_draw_quad(BOX_X1 + BOX_PAD_X, KB_COL_HDR_Y1 + 1.0f, BOX_X2 - BOX_PAD_X, KB_COL_HDR_Y2,
        POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_COL_HDR, alpha_factor));

    const int visible = std::min(n - s_ui.kb_scroll, KB_LIST_VISIBLE_ROWS);
    for (int r = 0; r < visible; ++r) {
        const int list_idx = s_ui.kb_scroll + r;
        const KeybindRow& row = s_ui.kb_rows[list_idx];
        const bool is_sel = (list_idx == s_ui.kb_selected);
        const bool is_cap = is_sel && s_ui.kb_capturing && (row.kind == KeybindRowKind::Action);
        const float ry = KB_ROW_Y0 + static_cast<float>(r) * KB_ROW_PITCH;

        if (row.kind == KeybindRowKind::Section) {
            PANEL_draw_quad(BOX_X1 + BOX_PAD_X, ry + 1.0f, row_hl_right_x, ry + KB_ROW_H - 1.0f,
                POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_SECTION_ROW, alpha_factor));
            PANEL_draw_quad(BOX_X1 + KB_SECTION_RULE_INSET_X, ry + KB_ROW_H - KB_SECTION_RULE_H,
                row_hl_right_x - KB_SECTION_RULE_INSET_X * 0.5f, ry + KB_ROW_H,
                POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_SECTION_RULE, alpha_factor));
        } else if (row.kind == KeybindRowKind::Action) {
            if (is_sel) {
                PANEL_draw_quad(BOX_X1 + BOX_PAD_X, ry, row_hl_right_x, ry + KB_ROW_H,
                    POLY_PAGE_COLOUR_ALPHA,
                    scale_alpha(is_cap ? BG_CAPTURE_ROW : BG_ROW_SEL, alpha_factor));
            }

            const float py1 = ry + KB_PILL_INSET_Y;
            const float py2 = ry + KB_ROW_H - KB_PILL_INSET_Y;
            const ULONG pill_col = is_cap
                ? BG_CAPTURE_PILL
                : (is_sel ? BG_BIND_PILL_SEL : BG_BIND_PILL);
            PANEL_draw_quad(KB_PILL_X1, py1, KB_PILL_X2, py2,
                POLY_PAGE_COLOUR_ALPHA, scale_alpha(pill_col, alpha_factor));

            if (is_cap) {
                const ULONG bcol = scale_alpha(BG_CAPTURE_BORDER, alpha_factor);
                PANEL_draw_quad(KB_PILL_X1, py1, KB_PILL_X2, py1 + BORDER_THICKNESS, POLY_PAGE_COLOUR_ALPHA, bcol);
                PANEL_draw_quad(KB_PILL_X1, py2 - BORDER_THICKNESS, KB_PILL_X2, py2, POLY_PAGE_COLOUR_ALPHA, bcol);
                PANEL_draw_quad(KB_PILL_X1, py1, KB_PILL_X1 + BORDER_THICKNESS, py2, POLY_PAGE_COLOUR_ALPHA, bcol);
                PANEL_draw_quad(KB_PILL_X2 - BORDER_THICKNESS, py1, KB_PILL_X2, py2, POLY_PAGE_COLOUR_ALPHA, bcol);
            }
        } else if (row.kind == KeybindRowKind::ResetDefaults && is_sel) {
            PANEL_draw_quad(BOX_X1 + BOX_PAD_X, ry, row_hl_right_x, ry + KB_ROW_H,
                POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_ROW_SEL, alpha_factor));
        }
    }

    if (scrollable) {
        const float track_h = KB_SCROLL_TRACK_Y2 - KB_SCROLL_TRACK_Y1;
        const float thumb_h = std::max(SCROLLBAR_MIN_THUMB_H,
            track_h * (static_cast<float>(KB_LIST_VISIBLE_ROWS) / static_cast<float>(n)));
        const int max_scroll = n - KB_LIST_VISIBLE_ROWS;
        const float scroll_frac = (max_scroll > 0)
            ? (static_cast<float>(s_ui.kb_scroll) / static_cast<float>(max_scroll))
            : 0.0f;
        const float thumb_y1 = KB_SCROLL_TRACK_Y1 + (track_h - thumb_h) * scroll_frac;
        const float thumb_y2 = thumb_y1 + thumb_h;

        PANEL_draw_quad(SCROLLBAR_X1, KB_SCROLL_TRACK_Y1, SCROLLBAR_X2, KB_SCROLL_TRACK_Y2,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_SCROLL_TRACK, alpha_factor));
        PANEL_draw_quad(SCROLLBAR_X1, thumb_y1, SCROLLBAR_X2, thumb_y2,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_SCROLL_THUMB, alpha_factor));

        const bool has_above = (s_ui.kb_scroll > 0);
        const bool has_below = (s_ui.kb_scroll + KB_LIST_VISIBLE_ROWS < n);
        draw_scroll_arrow(SCROLLBAR_CENTRE_X, KB_SCROLL_ARROW_TOP_Y1, /*point_up=*/true,
            scale_alpha(has_above ? BG_SCROLL_ARROW_ACTIVE : BG_SCROLL_ARROW_DIM, alpha_factor));
        draw_scroll_arrow(SCROLLBAR_CENTRE_X, KB_SCROLL_ARROW_BOT_Y2 - SCROLL_ARROW_H, /*point_up=*/false,
            scale_alpha(has_below ? BG_SCROLL_ARROW_ACTIVE : BG_SCROLL_ARROW_DIM, alpha_factor));
    }

    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);

    // ---- Pass 2: Header, columns, rows, Xbox/PS glyphs, hints, footer -----
    if (in_pause) {
        MENUFONT_AltScope _alt_font;
        MENUFONT_fadein_draw(VIRTUAL_CENTRE_X, PAUSE_TITLE_Y, MAX_BYTE_I, LOC_own_menu("SETTINGS"));
    }

    // Header bar showing active scheme (+ Classic-mode gamepad note)
    const char* hdr_title = is_classic
        ? LOC_own("KEY BINDINGS: CLASSIC (1999)")
        : LOC_own("KEY BINDINGS: MODERN");
    const char* gp_note = is_classic ? LOC_own("Gamepad always uses Modern controls") : nullptr;

    SLONG hdr_max_px = KB_HDR_TOTAL_MAX_PX;
    if (is_classic) {
        const SLONG note_base_w = measure_text_px_scaled(gp_note, KB_HDR_NOTE_BASE_SCALE);
        const SLONG reserved_for_note = std::min(note_base_w, KB_HDR_NOTE_MIN_BUDGET_PX);
        hdr_max_px = std::max<SLONG>(0, KB_HDR_USABLE_PAIR_PX - reserved_for_note);
    }

    const SLONG hdr_scale = fit_font_scale(hdr_title, hdr_max_px, SMALL_FONT_SCALE, KB_HDR_TITLE_MIN_SCALE);
    const std::string hdr_fit = truncate_to_px_scaled(hdr_title, hdr_max_px, hdr_scale);
    draw_shadow_text(hdr_fit.c_str(), ROW_LABEL_X, KB_HDR_TEXT_Y + scaled_text_y_adjust(hdr_scale),
        COL_GOLD, text_fade, hdr_scale);

    if (is_classic) {
        const SLONG hdr_actual_w = measure_text_px_scaled(hdr_fit.c_str(), hdr_scale);
        const SLONG note_max_px = std::max<SLONG>(0, KB_HDR_USABLE_PAIR_PX - hdr_actual_w);
        const SLONG note_scale = fit_font_scale(gp_note, note_max_px, KB_HDR_NOTE_BASE_SCALE, KB_HDR_NOTE_MIN_SCALE);
        const std::string note_fit = truncate_to_px_scaled(gp_note, note_max_px, note_scale);
        draw_shadow_right_scaled(note_fit.c_str(), ROW_VALUE_RIGHT_X,
            KB_HDR_TEXT_Y + scaled_text_y_adjust(note_scale), COL_DIM, text_fade, note_scale);
    }

    // Column headers
    const SLONG col_hdr_y = KB_COL_HDR_TEXT_Y + scaled_text_y_adjust(KB_COL_HDR_SCALE);
    draw_shadow_text(LOC_own("ACTION"), KB_COL_ACTION_X, col_hdr_y, COL_DIM, text_fade, KB_COL_HDR_SCALE);
    draw_shadow_centred(is_classic ? LOC_own("KEY") : LOC_own("KEY / MOUSE"),
        KB_COL_KBM_CX, col_hdr_y, COL_DIM, text_fade, KB_COL_HDR_SCALE);
    draw_shadow_centred(LOC_own("GAMEPAD"), KB_COL_GP_CX, col_hdr_y, COL_DIM, text_fade, KB_COL_HDR_SCALE);

    // Rows
    const GlyphDevice active_gp_dev = input_glyph_active_gamepad_device();
    for (int r = 0; r < visible; ++r) {
        const int list_idx = s_ui.kb_scroll + r;
        const KeybindRow& row = s_ui.kb_rows[list_idx];
        const bool is_sel = (list_idx == s_ui.kb_selected);
        const bool is_cap = is_sel && s_ui.kb_capturing && (row.kind == KeybindRowKind::Action);
        const float ry = KB_ROW_Y0 + static_cast<float>(r) * KB_ROW_PITCH;
        const SLONG text_y = static_cast<SLONG>(ry) + KB_ROW_TEXT_Y_OFFSET;

        if (row.kind == KeybindRowKind::Section) {
            const char* sec_lbl = KEYBINDS_section_label(static_cast<KeybindSection>(row.value));
            draw_shadow_text(sec_lbl, KB_COL_ACTION_X, text_y, COL_GOLD, text_fade);
        } else if (row.kind == KeybindRowKind::Action) {
            const char* act_lbl = is_classic
                ? KEYBINDS_classic_label(static_cast<ClassicAction>(row.value))
                : KEYBINDS_modern_label(static_cast<ModernAction>(row.value));
            const SLONG lbl_scale = fit_font_scale(act_lbl, KB_COL_ACTION_MAX_PX, SMALL_FONT_SCALE, KB_COL_ACTION_MIN_SCALE);
            const std::string lbl_fit = truncate_to_px_scaled(act_lbl, KB_COL_ACTION_MAX_PX, lbl_scale);
            draw_shadow_text(lbl_fit.c_str(), KB_COL_ACTION_X, text_y + scaled_text_y_adjust(lbl_scale),
                is_sel ? COL_WHITE : COL_NORMAL, text_fade, lbl_scale);

            // Key / Mouse pill text
            const KbmBind bind = is_classic
                ? KEYBINDS_get_classic(static_cast<ClassicAction>(row.value))
                : KEYBINDS_get_modern(static_cast<ModernAction>(row.value));
            const char* bind_text = is_cap ? LOC_own("PRESS KEY...") : KEYBINDS_format_bind(bind);
            const SLONG pill_scale = fit_font_scale(bind_text, KB_PILL_TEXT_MAX_PX, SMALL_FONT_SCALE, KB_PILL_MIN_SCALE);
            const std::string pill_fit = truncate_to_px_scaled(bind_text, KB_PILL_TEXT_MAX_PX, pill_scale);
            const ULONG pill_text_col = is_cap
                ? COL_WHITE
                : (bind.kind == KBM_BIND_NONE ? COL_MUTED : (is_sel ? COL_ACCENT : COL_WHITE));
            draw_shadow_centred(pill_fit.c_str(), KB_COL_KBM_CX,
                text_y + scaled_text_y_adjust(pill_scale), pill_text_col, text_fade, pill_scale);

            // Gamepad Xbox / PlayStation glyph column (read-only, full opacity via input_glyph_draw_cell)
            const KeybindActionInfo& info = is_classic
                ? KEYBINDS_classic_info(static_cast<ClassicAction>(row.value))
                : KEYBINDS_modern_info(static_cast<ModernAction>(row.value));
            const char* id1 = (active_gp_dev == GLYPH_DEV_PS) ? info.glyph_ps_primary : info.glyph_xbox_primary;
            const char* id2 = (active_gp_dev == GLYPH_DEV_PS) ? info.glyph_ps_secondary : info.glyph_xbox_secondary;

            if (!id1) {
                draw_shadow_centred("--", KB_COL_GP_CX, text_y, COL_MUTED, text_fade);
            } else if (!id2) {
                const float adv = input_glyph_cell_advance(KB_GLYPH_SINGLE_H);
                const float gx = static_cast<float>(KB_COL_GP_CX) - adv * 0.5f;
                const float gy = ry + (KB_ROW_H - KB_GLYPH_SINGLE_H) * 0.5f;
                draw_gamepad_glyph_id(id1, gx, gy, KB_GLYPH_SINGLE_H, glyph_alpha);
            } else {
                // 2-icon chord (Grenade: D-pad Up + D-pad Right)
                const float adv = input_glyph_cell_advance(KB_GLYPH_CHORD_H);
                const float plus_w = static_cast<float>(measure_text_px("+"));
                const float total_w = adv + KB_GLYPH_CHORD_GAP + plus_w + KB_GLYPH_CHORD_GAP + adv;
                const float x1 = static_cast<float>(KB_COL_GP_CX) - total_w * 0.5f;
                const float x_plus = x1 + adv + KB_GLYPH_CHORD_GAP;
                const float x2 = x_plus + plus_w + KB_GLYPH_CHORD_GAP;
                const float gy = ry + (KB_ROW_H - KB_GLYPH_CHORD_H) * 0.5f;
                draw_gamepad_glyph_id(id1, x1, gy, KB_GLYPH_CHORD_H, glyph_alpha);
                draw_shadow_text("+", static_cast<SLONG>(x_plus), text_y, COL_DIM, text_fade);
                draw_gamepad_glyph_id(id2, x2, gy, KB_GLYPH_CHORD_H, glyph_alpha);
            }
        } else if (row.kind == KeybindRowKind::ResetDefaults) {
            const char* reset_raw = LOC_own("Reset to Defaults");
            const std::string reset_str = is_sel
                ? (std::string("> ") + reset_raw + " <")
                : std::string(reset_raw);
            draw_shadow_centred(reset_str.c_str(), VIRTUAL_CENTRE_X, text_y,
                is_sel ? COL_GOLD : COL_NORMAL, text_fade);
        }
    }

    // Info / hint strip
    const char* active_hint = "";
    if (s_ui.kb_selected >= 0 && s_ui.kb_selected < n) {
        const KeybindRow& sel = s_ui.kb_rows[s_ui.kb_selected];
        if (sel.kind == KeybindRowKind::Action) {
            active_hint = is_classic
                ? KEYBINDS_classic_hint(static_cast<ClassicAction>(sel.value))
                : KEYBINDS_modern_hint(static_cast<ModernAction>(sel.value));
        } else if (sel.kind == KeybindRowKind::ResetDefaults) {
            active_hint = is_classic
                ? LOC_own("Restore all Classic 1999 key bindings to their default values.")
                : LOC_own("Restore all Modern key bindings to their default values.");
        }
    }

    if (s_ui.kb_capturing) {
        const char* prompt = is_classic
            ? LOC_own("Press a key (Esc to cancel)")
            : LOC_own("Press key or mouse button (Esc to cancel)");
        draw_shadow_text(truncate_to_px(prompt, INFO_WRAP_W).c_str(), INFO_TEXT_X, INFO_LINE0_Y, COL_GOLD, text_fade);

        if (kb_status_active()) {
            draw_shadow_text(truncate_to_px(s_ui.kb_status_text, INFO_WRAP_W).c_str(),
                INFO_TEXT_X, INFO_LINE0_Y + INFO_LINE_PITCH, COL_ACCENT, text_fade);
        } else {
            draw_shadow_text(truncate_to_px(active_hint, INFO_WRAP_W).c_str(),
                INFO_TEXT_X, INFO_LINE0_Y + INFO_LINE_PITCH, COL_DIM, text_fade);
        }
    } else if (kb_status_active()) {
        draw_shadow_text(truncate_to_px(s_ui.kb_status_text, INFO_WRAP_W).c_str(),
            INFO_TEXT_X, INFO_LINE0_Y, COL_GOLD, text_fade);
        draw_shadow_text(truncate_to_px(active_hint, INFO_WRAP_W).c_str(),
            INFO_TEXT_X, INFO_LINE0_Y + INFO_LINE_PITCH, COL_DIM, text_fade);
    } else {
        const std::vector<std::string> lines = wrap_text_lines(active_hint, INFO_WRAP_W, 2);
        for (size_t li = 0; li < lines.size(); ++li) {
            draw_shadow_text(lines[li].c_str(), INFO_TEXT_X,
                INFO_LINE0_Y + static_cast<SLONG>(li) * INFO_LINE_PITCH, COL_DIM, text_fade);
        }
    }

    // Footer legend
    const char* footer_text = s_ui.kb_capturing
        ? (is_classic
            ? LOC_own("PRESS ANY KEY TO BIND  ESC: CANCEL")
            : LOC_own("PRESS ANY KEY OR MOUSE BUTTON TO BIND  ESC: CANCEL"))
        : LOC_own("UP/DOWN: SELECT  ENTER: REBIND  ESC: BACK");
    const SLONG footer_scale = fit_font_scale(footer_text, FOOTER_MAX_W, FOOTER_BASE_SCALE, FOOTER_MIN_SCALE);
    const std::string footer_fit = truncate_to_px_scaled(footer_text, FOOTER_MAX_W, footer_scale);
    draw_shadow_centred(footer_fit.c_str(), VIRTUAL_CENTRE_X,
        FOOTER_Y + scaled_text_y_adjust(footer_scale), COL_FOOTER, text_fade, footer_scale);

    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);
}

float about_link_row_y(int idx)
{
    if (idx < ABOUT_PROJECT_LINK_COUNT)
        return ABOUT_PROJECT_LINKS_Y0 + static_cast<float>(idx) * ABOUT_ROW_PITCH;
    return ABOUT_ATTRIB_LINKS_Y0 + static_cast<float>(idx - ABOUT_PROJECT_LINK_COUNT) * ABOUT_ROW_PITCH;
}

void render_about_subview(float alpha_factor, bool in_pause)
{
    PolyPage::UIModeScope _ui_scope(ui_coords::UIAnchor::CENTER_CENTER);

    const SWORD text_fade = static_cast<SWORD>(std::clamp(
        static_cast<int>((1.0f - alpha_factor) * MAX_BYTE_F), 0, MAX_BYTE_I));
    const ULONG bg_panel = in_pause ? BG_PANEL_PAUSE : BG_PANEL_FE;
    const ULONG bg_detail = in_pause ? BG_DETAIL_PAUSE : BG_DETAIL_FE;
    const int sel_idx = std::clamp(s_ui.about_selected, 0, ABOUT_TOTAL_LINK_COUNT - 1);

    // ---- Pass 1: Panels, selected link highlight, attribution divider -----
    PANEL_draw_quad(BOX_X1, TABS_Y1, BOX_X2, TABS_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_panel, alpha_factor));
    PANEL_draw_quad(BOX_X1, LIST_Y1, BOX_X2, LIST_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_panel, alpha_factor));
    PANEL_draw_quad(BOX_X1, INFO_Y1, BOX_X2, INFO_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_detail, alpha_factor));

    const float sel_y = about_link_row_y(sel_idx);
    PANEL_draw_quad(BOX_X1 + BOX_PAD_X, sel_y, BOX_X2 - BOX_PAD_X, sel_y + ABOUT_ROW_H,
        POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_ROW_SEL, alpha_factor));

    PANEL_draw_quad(BOX_X1 + KB_SECTION_RULE_INSET_X, ABOUT_DIVIDER_Y,
        BOX_X2 - KB_SECTION_RULE_INSET_X, ABOUT_DIVIDER_Y + ABOUT_DIVIDER_H,
        POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_DIVIDER, alpha_factor));

    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);

    // ---- Pass 2: Header, intro copy, project & attribution links, footer --
    if (in_pause) {
        MENUFONT_AltScope _alt_font;
        MENUFONT_fadein_draw(VIRTUAL_CENTRE_X, PAUSE_TITLE_Y, MAX_BYTE_I, LOC_own_menu("SETTINGS"));
    }

    draw_shadow_text(LOC_own("ABOUT"), ROW_LABEL_X, KB_HDR_TEXT_Y, COL_GOLD, text_fade);

    const std::string ver_str = std::string("OpenChaos v") + OPENCHAOS_VERSION;
    draw_shadow_right(ver_str.c_str(), ROW_VALUE_RIGHT_X, KB_HDR_TEXT_Y, COL_ACCENT, text_fade);

    // Intro copy
    draw_shadow_text(truncate_to_px(LOC_own("We restore classic games."), INFO_WRAP_W).c_str(),
        ROW_LABEL_X, ABOUT_INTRO_Y0, COL_WHITE, text_fade);

    const std::vector<std::string> intro_lines = wrap_text_lines(
        LOC_own("If you want to see what else we make or support the project, here are our links:"),
        INFO_WRAP_W, 2);
    for (size_t li = 0; li < intro_lines.size(); ++li) {
        draw_shadow_text(intro_lines[li].c_str(), ROW_LABEL_X,
            ABOUT_INTRO_LINE2_Y + static_cast<SLONG>(li) * INFO_LINE_PITCH, COL_NORMAL, text_fade);
    }

    // Attribution section header
    draw_shadow_text(LOC_own("Based on:"), ROW_LABEL_X, ABOUT_ATTRIB_HDR_Y, COL_GOLD, text_fade);

    // All 5 clickable link rows (0..2 project links, 3..4 attribution source repos)
    for (int i = 0; i < ABOUT_TOTAL_LINK_COUNT; ++i) {
        const bool is_sel = (i == sel_idx);
        const SLONG text_y = static_cast<SLONG>(about_link_row_y(i)) + ABOUT_ROW_TEXT_Y_OFFSET;

        std::string lbl = about_link_label(i);
        if (is_sel)
            lbl = "> " + lbl;
        const std::string lbl_fit = truncate_to_px(lbl, ABOUT_LABEL_MAX_PX);
        draw_shadow_text(lbl_fit.c_str(), ROW_LABEL_X, text_y,
            is_sel ? COL_GOLD : COL_NORMAL, text_fade);

        const char* disp_url = k_about_links[i].display_url;
        const SLONG url_scale = fit_font_scale(disp_url, ABOUT_URL_MAX_PX, SMALL_FONT_SCALE, ABOUT_URL_MIN_SCALE);
        const std::string url_fit = truncate_to_px_scaled(disp_url, ABOUT_URL_MAX_PX, url_scale);
        draw_shadow_right_scaled(url_fit.c_str(), ABOUT_URL_RIGHT_X,
            text_y + scaled_text_y_adjust(url_scale),
            is_sel ? COL_ACCENT : COL_DIM, text_fade, url_scale);
    }

    // Info strip: feedback or description + full URL
    if (about_status_active()) {
        draw_shadow_text(truncate_to_px(s_ui.about_status_text, INFO_WRAP_W).c_str(),
            INFO_TEXT_X, INFO_LINE0_Y, COL_GOLD, text_fade);
        draw_shadow_text(truncate_to_px(k_about_links[sel_idx].url, INFO_WRAP_W).c_str(),
            INFO_TEXT_X, INFO_LINE0_Y + INFO_LINE_PITCH, COL_DIM, text_fade);
    } else {
        draw_shadow_text(truncate_to_px(about_link_hint(sel_idx), INFO_WRAP_W).c_str(),
            INFO_TEXT_X, INFO_LINE0_Y, COL_DIM, text_fade);
        draw_shadow_text(truncate_to_px(k_about_links[sel_idx].url, INFO_WRAP_W).c_str(),
            INFO_TEXT_X, INFO_LINE0_Y + INFO_LINE_PITCH, COL_ACCENT, text_fade);
    }

    // Footer legend
    const char* footer_text = LOC_own("UP/DOWN: SELECT  ENTER: OPEN LINK  ESC: BACK");
    const SLONG footer_scale = fit_font_scale(footer_text, FOOTER_MAX_W, FOOTER_BASE_SCALE, FOOTER_MIN_SCALE);
    const std::string footer_fit = truncate_to_px_scaled(footer_text, FOOTER_MAX_W, footer_scale);
    draw_shadow_centred(footer_fit.c_str(), VIRTUAL_CENTRE_X,
        FOOTER_Y + scaled_text_y_adjust(footer_scale), COL_FOOTER, text_fade, footer_scale);

    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);
}

// ---------------------------------------------------------------------------
// Shared renderer (640x480 virtual space via PANEL_draw_quad + FONT2D)
// ---------------------------------------------------------------------------

void render_settings_shared(float alpha_factor, bool in_pause)
{
    if (s_ui.subview == SettingsSubView::KeyBindings) {
        render_keybinds_subview(alpha_factor, in_pause);
        return;
    }
    if (s_ui.subview == SettingsSubView::About) {
        render_about_subview(alpha_factor, in_pause);
        return;
    }

    PolyPage::UIModeScope _ui_scope(ui_coords::UIAnchor::CENTER_CENTER);

    const SWORD text_fade = static_cast<SWORD>(std::clamp(
        static_cast<int>((1.0f - alpha_factor) * MAX_BYTE_F), 0, MAX_BYTE_I));
    const ULONG bg_panel = in_pause ? BG_PANEL_PAUSE : BG_PANEL_FE;
    const ULONG bg_detail = in_pause ? BG_DETAIL_PAUSE : BG_DETAIL_FE;

    const int n = static_cast<int>(s_ui.rows.size());
    const int num_tabs = static_cast<int>(SettingsTab::Count);
    const bool pending = has_pending_restart();
    const bool scrollable = (n > LIST_VISIBLE_ROWS);
    const float row_hl_right_x = scrollable ? ROW_HL_RIGHT_SCROLL_X : (BOX_X2 - BOX_PAD_X);
    const SLONG row_val_right_x = scrollable ? ROW_VALUE_RIGHT_SCROLL_X : ROW_VALUE_RIGHT_X;
    if (!pending)
        s_ui.apply_bar_focused = false;
    clamp_scroll();

    // Size the Apply & Restart button dynamically (with generous floor/padding)
    // so English and localized labels fit untruncated without crowding the left notice.
    const char* apply_btn_raw = pending ? LOC_own("Apply & Restart") : "";
    float apply_btn_x1 = APPLY_BTN_X2 - APPLY_BTN_MIN_W;
    if (pending) {
        const SLONG apply_raw_w = measure_text_px_scaled(apply_btn_raw, SMALL_FONT_SCALE);
        const float desired_w = static_cast<float>(apply_raw_w) + APPLY_BTN_PAD_X * 2.0f;
        const float btn_w = std::clamp(desired_w, APPLY_BTN_MIN_W, APPLY_BTN_MAX_W);
        apply_btn_x1 = APPLY_BTN_X2 - btn_w;
    }

    // ---- Pass 1: Translucent panels, tab pill, row highlight, slider bars --
    PANEL_draw_quad(BOX_X1, TABS_Y1, BOX_X2, TABS_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_panel, alpha_factor));
    PANEL_draw_quad(BOX_X1, LIST_Y1, BOX_X2, LIST_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_panel, alpha_factor));
    PANEL_draw_quad(BOX_X1, INFO_Y1, BOX_X2, INFO_Y2, POLY_PAGE_COLOUR_ALPHA, scale_alpha(bg_detail, alpha_factor));

    // Active tab pill
    const float tab_w = (BOX_X2 - BOX_X1 - BOX_PAD_X * 2.0f) / static_cast<float>(num_tabs);
    const float tx1 = BOX_X1 + BOX_PAD_X + static_cast<float>(s_ui.tab_idx) * tab_w;
    const float tx2 = tx1 + tab_w - TAB_GAP_X;
    PANEL_draw_quad(tx1, TABS_Y1 + TAB_INSET_Y, tx2, TABS_Y2 - TAB_INSET_Y,
        POLY_PAGE_COLOUR_ALPHA,
        scale_alpha(s_ui.tab_bar_focused ? BG_TAB_FOCUS : BG_TAB_SEL, alpha_factor));

    if (s_ui.tab_bar_focused) {
        const ULONG bcol = scale_alpha(BG_TAB_BORDER, alpha_factor);
        PANEL_draw_quad(tx1, TABS_Y1 + TAB_INSET_Y, tx2, TABS_Y1 + TAB_INSET_Y + BORDER_THICKNESS, POLY_PAGE_COLOUR_ALPHA, bcol);
        PANEL_draw_quad(tx1, TABS_Y2 - TAB_INSET_Y - BORDER_THICKNESS, tx2, TABS_Y2 - TAB_INSET_Y, POLY_PAGE_COLOUR_ALPHA, bcol);
    }

    // Selected row highlight + inline slider tracks/fills
    const int visible = std::min(n - s_ui.scroll, LIST_VISIBLE_ROWS);
    for (int r = 0; r < visible; ++r) {
        const int list_idx = s_ui.scroll + r;
        const RowId row = s_ui.rows[list_idx];
        const bool is_sel = !s_ui.tab_bar_focused && !s_ui.apply_bar_focused && (list_idx == s_ui.selected_row);
        const bool disabled = is_row_disabled(row);
        const float ry = LIST_ROW_Y0 + static_cast<float>(r) * LIST_ROW_PITCH;

        if (is_sel) {
            PANEL_draw_quad(BOX_X1 + BOX_PAD_X, ry, row_hl_right_x, ry + LIST_ROW_H,
                POLY_PAGE_COLOUR_ALPHA,
                scale_alpha(disabled ? BG_ROW_SEL_DISABLED : BG_ROW_SEL, alpha_factor));
        }

        float slider_frac = 0.0f;
        if (row_slider_fraction(row, &slider_frac)) {
            const float sy = ry + SLIDER_Y_OFFSET;
            PANEL_draw_quad(SLIDER_X1, sy, SLIDER_X1 + SLIDER_W, sy + SLIDER_H,
                POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_SLIDER_TRACK, alpha_factor));
            const float clamped_frac = std::clamp(slider_frac, 0.0f, 1.0f);
            if (clamped_frac > 0.0f) {
                const ULONG fill_col = disabled
                    ? BG_SLIDER_FILL_DISABLED
                    : (is_sel ? BG_SLIDER_FILL_SEL : BG_SLIDER_FILL);
                PANEL_draw_quad(SLIDER_X1, sy, SLIDER_X1 + SLIDER_W * clamped_frac, sy + SLIDER_H,
                    POLY_PAGE_COLOUR_ALPHA,
                    scale_alpha(fill_col, alpha_factor));
            }
        }
    }

    // Scrollbar track, proportional thumb, and up/down chevron indicators
    if (scrollable) {
        const float track_h = SCROLLBAR_TRACK_Y2 - SCROLLBAR_TRACK_Y1;
        const float thumb_h = std::max(SCROLLBAR_MIN_THUMB_H,
            track_h * (static_cast<float>(LIST_VISIBLE_ROWS) / static_cast<float>(n)));
        const int max_scroll = n - LIST_VISIBLE_ROWS;
        const float scroll_frac = (max_scroll > 0)
            ? (static_cast<float>(s_ui.scroll) / static_cast<float>(max_scroll))
            : 0.0f;
        const float thumb_y1 = SCROLLBAR_TRACK_Y1 + (track_h - thumb_h) * scroll_frac;
        const float thumb_y2 = thumb_y1 + thumb_h;

        PANEL_draw_quad(SCROLLBAR_X1, SCROLLBAR_TRACK_Y1, SCROLLBAR_X2, SCROLLBAR_TRACK_Y2,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_SCROLL_TRACK, alpha_factor));
        PANEL_draw_quad(SCROLLBAR_X1, thumb_y1, SCROLLBAR_X2, thumb_y2,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_SCROLL_THUMB, alpha_factor));

        const bool has_above = (s_ui.scroll > 0);
        const bool has_below = (s_ui.scroll + LIST_VISIBLE_ROWS < n);
        draw_scroll_arrow(SCROLLBAR_CENTRE_X, SCROLL_ARROW_TOP_Y1, /*point_up=*/true,
            scale_alpha(has_above ? BG_SCROLL_ARROW_ACTIVE : BG_SCROLL_ARROW_DIM, alpha_factor));
        draw_scroll_arrow(SCROLLBAR_CENTRE_X, SCROLL_ARROW_BOT_Y2 - SCROLL_ARROW_H, /*point_up=*/false,
            scale_alpha(has_below ? BG_SCROLL_ARROW_ACTIVE : BG_SCROLL_ARROW_DIM, alpha_factor));
    }

    // Pending-restart banner & Apply & Restart button pill (Main Menu only)
    if (pending) {
        PANEL_draw_quad(BOX_X1 + BOX_PAD_X, PENDING_BAR_Y1, BOX_X2 - BOX_PAD_X, PENDING_BAR_Y2,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_PENDING_BAR, alpha_factor));
        PANEL_draw_quad(apply_btn_x1, PENDING_BAR_Y1 + 1.0f, APPLY_BTN_X2, PENDING_BAR_Y2 - 1.0f,
            POLY_PAGE_COLOUR_ALPHA,
            scale_alpha(s_ui.apply_bar_focused ? BG_APPLY_BTN_FOCUS : BG_APPLY_BTN, alpha_factor));
    }

    // Flush Pass 1 panels before drawing text on top.
    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);

    // ---- Pass 2: Header (Pause), tab labels, rows, hints, footer -----------
    if (in_pause) {
        MENUFONT_AltScope _alt_font;
        MENUFONT_fadein_draw(VIRTUAL_CENTRE_X, PAUSE_TITLE_Y, MAX_BYTE_I, LOC_own_menu("SETTINGS"));
    }

    // Tab labels
    for (int t = 0; t < num_tabs; ++t) {
        const SLONG cx = static_cast<SLONG>(BOX_X1 + BOX_PAD_X + (static_cast<float>(t) + 0.5f) * tab_w);
        const bool is_cur = (t == s_ui.tab_idx);
        const ULONG col = is_cur ? (s_ui.tab_bar_focused ? COL_GOLD : COL_WHITE) : COL_DIM;
        std::string lbl = tab_label(static_cast<SettingsTab>(t));
        if (is_cur && s_ui.tab_bar_focused)
            lbl = "< " + lbl + " >";
        draw_shadow_centred(lbl.c_str(), cx, static_cast<SLONG>(TABS_Y1) + TAB_TEXT_Y_OFFSET, col, text_fade);
    }

    // Settings rows
    for (int r = 0; r < visible; ++r) {
        const int list_idx = s_ui.scroll + r;
        const RowId row = s_ui.rows[list_idx];
        const bool is_sel = !s_ui.tab_bar_focused && !s_ui.apply_bar_focused && (list_idx == s_ui.selected_row);
        const bool disabled = is_row_disabled(row);
        const bool dirty = is_row_dirty(row);
        const SLONG text_y = static_cast<SLONG>(LIST_ROW_Y0 + static_cast<float>(r) * LIST_ROW_PITCH) + ROW_TEXT_Y_OFFSET;

        const ULONG label_col = disabled
            ? COL_MUTED
            : (dirty ? COL_GOLD : (is_sel ? COL_WHITE : COL_NORMAL));
        const std::string lbl_fit = truncate_to_px(row_label(row), ROW_LABEL_MAX_PX);
        draw_shadow_text(lbl_fit.c_str(), ROW_LABEL_X, text_y, label_col, text_fade);

        std::string val_str = row_value_text(row);
        const bool is_action = row_is_action_row(row);
        if (is_sel && !disabled && !is_action)
            val_str = "< " + val_str + " >";

        const ULONG val_col = disabled
            ? COL_MUTED
            : (dirty ? COL_GOLD : (is_action ? (is_sel ? COL_GOLD : COL_ACCENT) : (is_sel ? COL_ACCENT : COL_WHITE)));
        draw_shadow_right(val_str.c_str(), row_val_right_x, text_y, val_col, text_fade);

        if (dirty) {
            const SLONG val_w = measure_text_px(val_str);
            draw_shadow_right(LOC_own("[Restart]"),
                row_val_right_x - val_w - ROW_RESTART_TAG_GAP_PX, text_y, COL_GOLD, text_fade);
        }
    }

    // Info / hint strip
    const char* active_hint = "";
    if (s_ui.tab_bar_focused) {
        active_hint = LOC_own("Use Left/Right or Q/E (LB/RB) to switch category tabs.");
    } else if (s_ui.apply_bar_focused) {
        active_hint = LOC_own("Press Enter to save display/language changes and restart.");
    } else if (n > 0) {
        active_hint = row_hint(s_ui.rows[s_ui.selected_row]);
    }

    if (pending) {
        const SLONG apply_btn_centre_x = static_cast<SLONG>((apply_btn_x1 + APPLY_BTN_X2) * 0.5f);
        const SLONG apply_btn_text_max_px = std::max<SLONG>(0,
            static_cast<SLONG>(APPLY_BTN_X2 - apply_btn_x1 - APPLY_BTN_PAD_X * 2.0f));
        const SLONG apply_scale = fit_font_scale(
            apply_btn_raw, apply_btn_text_max_px, SMALL_FONT_SCALE, PENDING_MIN_FONT_SCALE);
        const std::string apply_lbl = truncate_to_px_scaled(apply_btn_raw, apply_btn_text_max_px, apply_scale);
        draw_shadow_centred(apply_lbl.c_str(),
            apply_btn_centre_x, PENDING_TEXT_Y + scaled_text_y_adjust(apply_scale),
            s_ui.apply_bar_focused ? COL_WHITE : COL_GOLD, text_fade, apply_scale);

        const char* pending_raw = LOC_own("Restart required for highlighted changes");
        const SLONG pending_msg_max_px = std::max<SLONG>(0,
            static_cast<SLONG>(apply_btn_x1) - INFO_TEXT_X - PENDING_BAR_GAP_PX);
        const SLONG pending_scale = fit_font_scale(
            pending_raw, pending_msg_max_px, SMALL_FONT_SCALE, PENDING_MIN_FONT_SCALE);
        const std::string pending_msg = truncate_to_px_scaled(pending_raw, pending_msg_max_px, pending_scale);
        draw_shadow_text(pending_msg.c_str(), INFO_TEXT_X,
            PENDING_TEXT_Y + scaled_text_y_adjust(pending_scale), COL_GOLD, text_fade, pending_scale);

        const std::string one_line = truncate_to_px(active_hint, INFO_WRAP_W);
        draw_shadow_text(one_line.c_str(), INFO_TEXT_X, PENDING_HINT_Y, COL_DIM, text_fade);
    } else {
        const std::vector<std::string> lines = wrap_text_lines(active_hint, INFO_WRAP_W, 2);
        for (size_t li = 0; li < lines.size(); ++li) {
            draw_shadow_text(lines[li].c_str(), INFO_TEXT_X,
                INFO_LINE0_Y + static_cast<SLONG>(li) * INFO_LINE_PITCH, COL_DIM, text_fade);
        }
    }

    // Footer legend (scaled to fit comfortably inside BOX_X1..BOX_X2 with margins)
    const char* footer_text = pending
        ? LOC_own("UP/DOWN: SELECT  LEFT/RIGHT: CHANGE  Q/E: TABS  ESC: APPLY/DISCARD")
        : LOC_own("UP/DOWN: SELECT  LEFT/RIGHT: CHANGE  Q/E: TABS  ESC: BACK");
    const SLONG footer_scale = fit_font_scale(footer_text, FOOTER_MAX_W, FOOTER_BASE_SCALE, FOOTER_MIN_SCALE);
    const std::string footer_fit = truncate_to_px_scaled(footer_text, FOOTER_MAX_W, footer_scale);
    draw_shadow_centred(footer_fit.c_str(), VIRTUAL_CENTRE_X,
        FOOTER_Y + scaled_text_y_adjust(footer_scale), COL_FOOTER, text_fade, footer_scale);

    // ---- Pass 3 (optional): Apply & Restart vs Discard & Back modal --------
    if (s_ui.modal_open && !in_pause) {
        POLY_frame_draw(UC_FALSE, UC_FALSE);
        POLY_frame_init(UC_FALSE, UC_FALSE);

        // Pass 3a: Dim overlay, modal dialog box, gold border, selected button fill
        PANEL_draw_quad(0.0f, 0.0f, VIRTUAL_SCREEN_W, VIRTUAL_SCREEN_H,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_MODAL_DIM, alpha_factor));
        PANEL_draw_quad(MODAL_X1, MODAL_Y1, MODAL_X2, MODAL_Y2,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_MODAL_BOX, alpha_factor));

        const ULONG bcol = scale_alpha(BG_MODAL_BORDER, alpha_factor);
        PANEL_draw_quad(MODAL_X1, MODAL_Y1, MODAL_X2, MODAL_Y1 + BORDER_THICKNESS, POLY_PAGE_COLOUR_ALPHA, bcol);
        PANEL_draw_quad(MODAL_X1, MODAL_Y2 - BORDER_THICKNESS, MODAL_X2, MODAL_Y2, POLY_PAGE_COLOUR_ALPHA, bcol);
        PANEL_draw_quad(MODAL_X1, MODAL_Y1, MODAL_X1 + BORDER_THICKNESS, MODAL_Y2, POLY_PAGE_COLOUR_ALPHA, bcol);
        PANEL_draw_quad(MODAL_X2 - BORDER_THICKNESS, MODAL_Y1, MODAL_X2, MODAL_Y2, POLY_PAGE_COLOUR_ALPHA, bcol);

        const float sel_y = MODAL_BTN0_Y1 + static_cast<float>(s_ui.modal_selection) * MODAL_BTN_PITCH;
        PANEL_draw_quad(MODAL_BTN_X1, sel_y, MODAL_BTN_X2, sel_y + MODAL_BTN_H,
            POLY_PAGE_COLOUR_ALPHA, scale_alpha(BG_ROW_SEL, alpha_factor));

        POLY_frame_draw(UC_FALSE, UC_FALSE);
        POLY_frame_init(UC_FALSE, UC_FALSE);

        // Pass 3b: Modal text
        draw_shadow_centred(LOC_own("RESTART REQUIRED"), VIRTUAL_CENTRE_X, MODAL_TITLE_Y, COL_GOLD, text_fade);

        const std::vector<std::string> msg_lines = wrap_text_lines(
            LOC_own("Apply display or language changes and restart the game?"), MODAL_MSG_WRAP_W, 2);
        for (size_t li = 0; li < msg_lines.size(); ++li) {
            draw_shadow_centred(msg_lines[li].c_str(), VIRTUAL_CENTRE_X,
                MODAL_MSG_Y + static_cast<SLONG>(li) * INFO_LINE_PITCH, COL_WHITE, text_fade);
        }

        const char* opt0 = LOC_own("Apply & Restart");
        const char* opt1 = LOC_own("Discard & Back");
        const std::string opt0_str = (s_ui.modal_selection == MODAL_OPTION_APPLY)
            ? (std::string("> ") + opt0 + " <")
            : std::string(opt0);
        const std::string opt1_str = (s_ui.modal_selection == MODAL_OPTION_DISCARD)
            ? (std::string("> ") + opt1 + " <")
            : std::string(opt1);

        draw_shadow_centred(opt0_str.c_str(), VIRTUAL_CENTRE_X,
            static_cast<SLONG>(MODAL_BTN0_Y1) + MODAL_BTN_TEXT_Y_OFFSET,
            (s_ui.modal_selection == MODAL_OPTION_APPLY) ? COL_GOLD : COL_DIM, text_fade);
        draw_shadow_centred(opt1_str.c_str(), VIRTUAL_CENTRE_X,
            static_cast<SLONG>(MODAL_BTN0_Y1 + MODAL_BTN_PITCH) + MODAL_BTN_TEXT_Y_OFFSET,
            (s_ui.modal_selection == MODAL_OPTION_DISCARD) ? COL_GOLD : COL_DIM, text_fade);
    }

    // Flush everything rendered under our UIModeScope before the scope pops,
    // leaving a clean open frame for the caller's trailing POLY_frame_draw().
    POLY_frame_draw(UC_FALSE, UC_FALSE);
    POLY_frame_init(UC_FALSE, UC_FALSE);
}

} // namespace

// ---------------------------------------------------------------------------
// Main Menu (Frontend) hooks
// ---------------------------------------------------------------------------

bool SETTINGS_frontend_intercept_config(SBYTE* out_mode)
{
    if (!g_feature_flags.ext_settings_menu || !out_mode)
        return false;
    if (*out_mode != FE_CONFIG)
        return false;
    *out_mode = FE_SETTINGS;
    return true;
}

void SETTINGS_frontend_on_mode(SBYTE mode, bool bDoTransition)
{
    if (!g_feature_flags.ext_settings_menu || mode != FE_SETTINGS)
        return;
    if (bDoTransition)
        FRONTEND_init_xition();
    menu_state.title = LOC_own_menu("SETTINGS");
    open_settings(/*in_pause=*/false);
}

void SETTINGS_frontend_display_overlay(void)
{
    if (!g_feature_flags.ext_settings_menu || menu_state.mode != FE_SETTINGS)
        return;
    const float alpha = std::clamp(static_cast<float>(fade_state) / FE_FADE_MAX, 0.0f, 1.0f);
    render_settings_shared(alpha, /*in_pause=*/false);
}

bool SETTINGS_frontend_handle_input(SLONG input, UBYTE any_button, UBYTE* out_res)
{
    if (!g_feature_flags.ext_settings_menu || menu_state.mode != FE_SETTINGS)
        return false;

    if (out_res)
        *out_res = 0;

    // Ignore input while transitioning out of FE_SETTINGS.
    if ((fade_mode & FE_FADE_OUT_MASK) == FE_FADE_OUT_STATE)
        return true;

    // Active key/mouse capture owns all input before any menu/cancel/confirm handling.
    if (SETTINGS_is_capturing_input()) {
        process_keybind_capture();
        return true;
    }

    const bool nav_up = (input & INPUT_MASK_FORWARDS) != 0;
    const bool nav_dn = (input & INPUT_MASK_BACKWARDS) != 0;
    const bool nav_lt = (input & INPUT_MASK_LEFT) != 0;
    const bool nav_rt = (input & INPUT_MASK_RIGHT) != 0;
    const bool cancel = input_key_just_pressed(ACT_MENU_CANCEL_KKEY)
        || ((input & INPUT_MASK_CANCEL) != 0);
    const bool confirm = input_key_just_pressed(ACT_MENU_CONFIRM_1_KKEY)
        || input_key_just_pressed(ACT_MENU_CONFIRM_2_KKEY)
        || input_key_just_pressed(ACT_MENU_CONFIRM_3_KKEY)
        || (any_button != 0);

    // Sub-views (Key Bindings and About) own input while open.
    if (s_ui.subview == SettingsSubView::KeyBindings) {
        handle_keybinds_nav(
            nav_up, nav_dn,
            input_key_just_pressed(ACT_MENU_FORM_PAGE_UP_KKEY),
            input_key_just_pressed(ACT_MENU_FORM_PAGE_DOWN_KKEY),
            input_key_just_pressed(ACT_MENU_PAGE_FIRST_KKEY),
            input_key_just_pressed(ACT_MENU_PAGE_LAST_KKEY),
            confirm, cancel);
        return true;
    }
    if (s_ui.subview == SettingsSubView::About) {
        handle_about_nav(
            nav_up, nav_dn,
            input_key_just_pressed(ACT_MENU_PAGE_FIRST_KKEY),
            input_key_just_pressed(ACT_MENU_PAGE_LAST_KKEY),
            confirm, cancel);
        return true;
    }

    // Confirmation modal owns all input while open.
    if (s_ui.modal_open) {
        if (cancel) {
            s_ui.modal_open = false;
            MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
            return true;
        }
        if (nav_up || nav_dn || nav_lt || nav_rt) {
            s_ui.modal_selection = (s_ui.modal_selection == MODAL_OPTION_APPLY)
                ? MODAL_OPTION_DISCARD
                : MODAL_OPTION_APPLY;
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
            return true;
        }
        if (confirm) {
            if (s_ui.modal_selection == MODAL_OPTION_APPLY) {
                commit_staged_and_restart(out_res);
            } else {
                // Discard & Back: leave staged fields unwritten in config.
                s_ui.modal_open = false;
                exit_frontend_settings();
            }
            return true;
        }
        return true;
    }

    if (cancel) {
        if (has_pending_restart()) {
            s_ui.modal_open = true;
            s_ui.modal_selection = MODAL_OPTION_APPLY;
            MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
        } else {
            exit_frontend_settings();
        }
        return true;
    }

    const bool tab_prev = (!ControlFlag && input_key_just_pressed(KKEY_Q))
        || input_btn_just_pressed(GBTN_L1);
    const bool tab_next = (!ControlFlag && input_key_just_pressed(KKEY_E))
        || input_btn_just_pressed(GBTN_R1);

    handle_common_nav(
        nav_up, nav_dn, nav_lt, nav_rt,
        tab_prev, tab_next,
        input_key_just_pressed(ACT_MENU_FORM_PAGE_UP_KKEY),
        input_key_just_pressed(ACT_MENU_FORM_PAGE_DOWN_KKEY),
        input_key_just_pressed(ACT_MENU_PAGE_FIRST_KKEY),
        input_key_just_pressed(ACT_MENU_PAGE_LAST_KKEY),
        confirm, out_res);
    return true;
}

// ---------------------------------------------------------------------------
// Pause Menu hooks (wired into gamemenu.cpp)
// ---------------------------------------------------------------------------

void SETTINGS_pause_menu_hook(UBYTE* row)
{
    if (!g_feature_flags.ext_settings_menu || !row)
        return;

    // Avoid duplicating if already present.
    for (int i = 1; i < PAUSE_MENU_WORD_CAP; ++i) {
        if (row[i] == SETTINGS_PAUSE_WORD_SENTINEL)
            return;
    }

    // Append into first free slot in word[1..GAMEMENU_MAX_WORDS-1].
    for (int i = 1; i < PAUSE_MENU_WORD_CAP; ++i) {
        if (row[i] == 0) {
            row[i] = SETTINGS_PAUSE_WORD_SENTINEL;
            return;
        }
    }
}

void SETTINGS_pause_open(void)
{
    if (!g_feature_flags.ext_settings_menu)
        return;
    open_settings(/*in_pause=*/true);
}

bool SETTINGS_is_capturing_input(void)
{
    if (!g_feature_flags.ext_settings_menu)
        return false;
    return s_ui.subview == SettingsSubView::KeyBindings && s_ui.kb_capturing;
}

bool SETTINGS_pause_handle_cancel(void)
{
    if (!g_feature_flags.ext_settings_menu)
        return false;
    // Defensive fallback: gamemenu.cpp suppresses pause-cancel while capturing,
    // so capture cancels inside process_keybind_capture(), but guard here too.
    if (s_ui.subview == SettingsSubView::KeyBindings && s_ui.kb_capturing) {
        exit_keybind_capture();
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        return true;
    }
    if (s_ui.subview != SettingsSubView::None) {
        s_ui.subview = SettingsSubView::None;
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        return true;
    }
    if (s_ui.modal_open) {
        s_ui.modal_open = false;
        MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
        return true;
    }
    MFX_play_stereo(1, S_MENU_CLICK_END, MFX_REPLACE);
    return false;
}

bool SETTINGS_pause_process(void)
{
    if (!g_feature_flags.ext_settings_menu)
        return false;

    // Pre-consume bypass: while capturing a key/mouse button, read raw edges
    // directly before the pause confirm pre-consume (input_key_force_release on
    // Space/Enter) or auto-repeat logic can swallow the bound key.
    if (SETTINGS_is_capturing_input()) {
        process_keybind_capture();
        return true;
    }

    const bool kb_up = input_key_held(ACT_MENU_NAV_UP_KKEY) || input_key_held(ACT_MENU_NAV_UP_ALT_KKEY);
    const bool kb_dn = input_key_held(ACT_MENU_NAV_DOWN_KKEY) || input_key_held(ACT_MENU_NAV_DOWN_ALT_KKEY);
    const bool kb_lt = input_key_held(ACT_MENU_NAV_LEFT_KKEY) || input_key_held(ACT_MENU_NAV_LEFT_ALT_KKEY);
    const bool kb_rt = input_key_held(ACT_MENU_NAV_RIGHT_KKEY) || input_key_held(ACT_MENU_NAV_RIGHT_ALT_KKEY);

    bool st_up = input_stick_held(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_UP_GDIR);
    bool st_dn = input_stick_held(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_DOWN_GDIR);
    bool st_lt = input_stick_held(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_LEFT_GDIR);
    bool st_rt = input_stick_held(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_RIGHT_GDIR);

    const bool dp_up = input_btn_held(ACT_MENU_NAV_UP_GBTN);
    const bool dp_dn = input_btn_held(ACT_MENU_NAV_DOWN_GBTN);
    const bool dp_lt = input_btn_held(ACT_MENU_NAV_LEFT_GBTN);
    const bool dp_rt = input_btn_held(ACT_MENU_NAV_RIGHT_GBTN);

    // Dominant-axis disambiguation for stick-only diagonal deflection.
    const bool kb_any = kb_up || kb_dn || kb_lt || kb_rt;
    const bool dp_any = dp_up || dp_dn || dp_lt || dp_rt;
    if (!kb_any && !dp_any && input_gamepad_connected()) {
        const bool st_y = st_up || st_dn;
        const bool st_x = st_lt || st_rt;
        if (st_y && st_x) {
            const int32_t lx_raw = input_stick_x_axis_raw(ACT_MENU_NAV_GAXIS);
            const int32_t ly_raw = input_stick_y_axis_raw(ACT_MENU_NAV_GAXIS);
            const int32_t dx = (lx_raw > STICK_AXIS_CENTER) ? (lx_raw - STICK_AXIS_CENTER) : (STICK_AXIS_CENTER - lx_raw);
            const int32_t dy = (ly_raw > STICK_AXIS_CENTER) ? (ly_raw - STICK_AXIS_CENTER) : (STICK_AXIS_CENTER - ly_raw);
            if (dy >= dx) {
                st_lt = false;
                st_rt = false;
            } else {
                st_up = false;
                st_dn = false;
            }
        }
    }

    const bool up_held = kb_up || st_up || dp_up;
    const bool dn_held = kb_dn || st_dn || dp_dn;
    const bool lt_held = kb_lt || st_lt || dp_lt;
    const bool rt_held = kb_rt || st_rt || dp_rt;

    const bool up_jp = input_key_just_pressed(ACT_MENU_NAV_UP_KKEY)
        || input_key_just_pressed(ACT_MENU_NAV_UP_ALT_KKEY)
        || (st_up && input_stick_just_pressed(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_UP_GDIR))
        || input_btn_just_pressed(ACT_MENU_NAV_UP_GBTN);
    const bool dn_jp = input_key_just_pressed(ACT_MENU_NAV_DOWN_KKEY)
        || input_key_just_pressed(ACT_MENU_NAV_DOWN_ALT_KKEY)
        || (st_dn && input_stick_just_pressed(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_DOWN_GDIR))
        || input_btn_just_pressed(ACT_MENU_NAV_DOWN_GBTN);
    const bool lt_jp = input_key_just_pressed(ACT_MENU_NAV_LEFT_KKEY)
        || input_key_just_pressed(ACT_MENU_NAV_LEFT_ALT_KKEY)
        || (st_lt && input_stick_just_pressed(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_LEFT_GDIR))
        || input_btn_just_pressed(ACT_MENU_NAV_LEFT_GBTN);
    const bool rt_jp = input_key_just_pressed(ACT_MENU_NAV_RIGHT_KKEY)
        || input_key_just_pressed(ACT_MENU_NAV_RIGHT_ALT_KKEY)
        || (st_rt && input_stick_just_pressed(ACT_MENU_NAV_GAXIS, ACT_MENU_NAV_RIGHT_GDIR))
        || input_btn_just_pressed(ACT_MENU_NAV_RIGHT_GBTN);

    bool nav_up = s_ui.ar_up.tick_combined(up_jp, up_held);
    bool nav_dn = s_ui.ar_down.tick_combined(dn_jp, dn_held);
    if (up_held && dn_held) {
        nav_up = false;
        nav_dn = false;
    }

    bool nav_lt = s_ui.ar_left.tick_combined(lt_jp, lt_held);
    bool nav_rt = s_ui.ar_right.tick_combined(rt_jp, rt_held);
    if (lt_held && rt_held) {
        nav_lt = false;
        nav_rt = false;
    }

    const bool tab_prev = (!ControlFlag && input_gameplay_enabled() && input_key_just_pressed(KKEY_Q))
        || input_btn_just_pressed(GBTN_L1);
    const bool tab_next = (!ControlFlag && input_gameplay_enabled() && input_key_just_pressed(KKEY_E))
        || input_btn_just_pressed(GBTN_R1);

    // Consume sticky press_pending on confirm (matching gamemenu.cpp) so a
    // Space/Enter/Cross toggle inside Settings cannot leak back into the Pause
    // Menu and auto-confirm Resume when pressing Esc.
    const bool confirm_kb1 = input_key_press_pending(ACT_MENU_CONFIRM_1_KKEY);
    const bool confirm_kb2 = input_key_press_pending(ACT_MENU_CONFIRM_2_KKEY);
    const bool confirm_kb3 = input_key_press_pending(ACT_MENU_CONFIRM_3_KKEY);
    const bool confirm_gp = input_btn_press_pending(ACT_MENU_CONFIRM_GBTN);
    const bool confirm = confirm_kb1 || confirm_kb2 || confirm_kb3 || confirm_gp;
    if (confirm_kb1)
        input_key_force_release(ACT_MENU_CONFIRM_1_KKEY);
    if (confirm_kb2)
        input_key_force_release(ACT_MENU_CONFIRM_2_KKEY);
    if (confirm_kb3)
        input_key_force_release(ACT_MENU_CONFIRM_3_KKEY);
    if (confirm_gp)
        input_btn_consume(ACT_MENU_CONFIRM_GBTN);

    const bool page_up = input_key_just_pressed(ACT_MENU_FORM_PAGE_UP_KKEY);
    const bool page_dn = input_key_just_pressed(ACT_MENU_FORM_PAGE_DOWN_KKEY);
    const bool home_key = input_key_just_pressed(ACT_MENU_PAGE_FIRST_KKEY);
    const bool end_key = input_key_just_pressed(ACT_MENU_PAGE_LAST_KKEY);

    if (s_ui.subview == SettingsSubView::KeyBindings) {
        handle_keybinds_nav(nav_up, nav_dn, page_up, page_dn, home_key, end_key, confirm, /*cancel=*/false);
        return true;
    }
    if (s_ui.subview == SettingsSubView::About) {
        handle_about_nav(nav_up, nav_dn, home_key, end_key, confirm, /*cancel=*/false);
        return true;
    }

    handle_common_nav(
        nav_up, nav_dn, nav_lt, nav_rt,
        tab_prev, tab_next,
        page_up, page_dn, home_key, end_key,
        confirm, /*out_res=*/nullptr);
    return true;
}

void SETTINGS_pause_draw(void)
{
    if (!g_feature_flags.ext_settings_menu)
        return;
    render_settings_shared(1.0f, /*in_pause=*/true);
}
