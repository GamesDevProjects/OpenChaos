// Localization mods: the Language submenu of the Options menu.
//
// In Options (FE_CONFIG), a Language button opens a dedicated selection screen
// (FE_CONFIG_LANGUAGE) listing English and every discovered mod, paginated when
// the list exceeds one screen. Selecting a language different from the active
// one opens a confirmation screen (FE_CONFIG_LANGUAGE_CONFIRM) with "Apply and
// restart", which writes the choice to OpenChaos.config.json and relaunches the
// process cleanly.

#include "engine/platform/uc_common.h"
#include "engine/platform/host.h" // HOST_request_restart
#include "localization/localization.h"
#include "localization/loc_internal.h"

#include "feature_flags.h"
#include "assets/sound_id.h" // S_MENU_CLICK_START, S_MENU_CLICK_END
#include "assets/xlat_str.h" // X_CANCEL, XLAT_str_ptr
#include "engine/audio/mfx.h" // MFX_play_stereo, MFX_REPLACE
#include "engine/graphics/text/menufont.h" // MENUFONT_Dimensions
#include "engine/input/input_frame.h" // input_key_just_pressed
#include "engine/io/oc_config.h" // OC_CONFIG_get_string, OC_CONFIG_set_string
#include "game/action_map/act_menu.h" // ACT_MENU_CONFIRM_*_KKEY, ACT_MENU_CANCEL_KKEY
#include "game/input_actions.h" // INPUT_MASK_LEFT, INPUT_MASK_RIGHT, INPUT_MASK_CANCEL
#include "ui/frontend/frontend.h" // OT_*, BIG_FONT_SCALE, FE_CONFIG_LANGUAGE*, FRONTEND_*
#include "ui/frontend/frontend_globals.h" // menu_data, menu_state, fade_mode, menu_mode_queued

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

// Texts of the submenu. Looked up in the table like every other own string.
// The English entry is not: a language is listed under its own name, and this
// one must stay readable with any mod.
static const char LOC_MENU_LABEL[] = "Language";
static const char LOC_MENU_RESTART_NOTE[] = "Restart to apply";
static const char LOC_MENU_APPLY_RESTART[] = "Apply and restart";
static const char LOC_MENU_PAGE[] = "Page";
static const char LOC_MENU_ENGLISH[] = "English";

// Layout of the rows, as FRONTEND_easy computes it for items from raw_menu_data:
// centred on the 640 px screen. Seven rows fit y = 100..400 at 50 px pitch
// without triggering FRONTEND_display_overlay scrolling.
#define LOC_MENU_CENTRE_X 320
#define LOC_MENU_DATA_ROWS ((int)(sizeof(menu_data) / sizeof(menu_data[0])))
// Up to 6 languages + Cancel = 7 rows on a single page.
#define LOC_MENU_MAX_SINGLE_PAGE 6
// When paginated: 5 languages + Page X / Y + Cancel = 7 rows per page.
#define LOC_MENU_PAGE_SIZE 5

// Stable storage for dynamic strings pointed to by menu_data[].Label while the
// Language or confirmation screen is open.
static std::vector<std::string> s_labels;
static int s_page = 0;
static int s_pending_choice = -1; // 0 = English, 1..mods = mod index + 1
static bool s_returning_from_confirm = false;

// What to show for a mod. Its display_name needs the font of its own language,
// and only the running mod's font is loaded, so a name it cannot draw gives way
// to the folder name, which the player can at least read and match.
static std::string choice_label(int mod)
{
    const std::string_view display = LOC_mod_display_name(mod);
    if (LOC_font_covers(display, true))
        return std::string(display);
    std::string folder = LOC_mod_name(mod);
    for (char& c : folder) {
        if ((unsigned char)c >= LOC_ASCII_LIMIT)
            c = '?';
    }
    return folder;
}

static std::string language_label(int lang_idx)
{
    if (lang_idx <= 0)
        return LOC_MENU_ENGLISH;
    return choice_label(lang_idx - 1);
}

// Choice matching the currently running language (0 = English, 1..mods = mod).
static int active_choice(int mods)
{
    const char* active = LOC_active_mod();
    if (!active || !active[0])
        return 0;
    for (int i = 0; i < mods; i++) {
        if (LOC_same_name(LOC_mod_name(i), active))
            return i + 1;
    }
    return 0;
}

// Choice matching the config: 0 is English, a stale name also falls back to it.
static int stored_choice(int mods)
{
    const std::string value = OC_CONFIG_get_string(LOC_CONFIG_SECTION, LOC_CONFIG_KEY, "");
    const std::string_view name = LOC_trim(value);
    if (name.empty())
        return 0;
    for (int i = 0; i < mods; i++) {
        if (LOC_same_name(LOC_mod_name(i), name))
            return i + 1;
    }
    return 0;
}

static UWORD centred_x(const char* label)
{
    SLONG w = 0, h = 0;
    MENUFONT_Dimensions((CBYTE*)label, w, h, -1, BIG_FONT_SCALE);
    const SLONG x = LOC_MENU_CENTRE_X - (w >> 1);
    return (UWORD)(x > 0 ? x : 0);
}

static void append_row(UBYTE type, CBYTE* label, SLONG data)
{
    if (menu_state.items >= LOC_MENU_DATA_ROWS)
        return;
    MenuData& row = menu_data[menu_state.items++];
    memset(&row, 0, sizeof(row));
    row.Type = type;
    row.Label = label;
    row.Data = data;
    row.X = centred_x(label);
}

static int total_languages(void)
{
    return 1 + LOC_mod_count();
}

static int page_count_for(int total)
{
    if (total <= LOC_MENU_MAX_SINGLE_PAGE)
        return 1;
    return (total + LOC_MENU_PAGE_SIZE - 1) / LOC_MENU_PAGE_SIZE;
}

static int page_size_for(int total)
{
    return (total <= LOC_MENU_MAX_SINGLE_PAGE) ? LOC_MENU_MAX_SINGLE_PAGE : LOC_MENU_PAGE_SIZE;
}

static void populate_language_page(void)
{
    const int mods = LOC_mod_count();
    const int total = 1 + mods;
    const int pages = page_count_for(total);
    const int per_page = page_size_for(total);

    if (s_page < 0)
        s_page = 0;
    if (s_page >= pages)
        s_page = pages - 1;

    const int start = s_page * per_page;
    const int count = std::min(per_page, total - start);
    const int active = active_choice(mods);

    memset(menu_data, 0, sizeof(menu_data));
    menu_state.items = 0;
    s_labels.clear();
    // Reserve upfront so push_back never invalidates c_str() pointers stored in menu_data[].
    s_labels.reserve((size_t)(count + (pages > 1 ? 1 : 0)));

    for (int i = 0; i < count; i++) {
        const int lang_idx = start + i;
        std::string text = language_label(lang_idx);
        if (lang_idx == active)
            text = "[" + text + "]";
        s_labels.push_back(std::move(text));
        append_row(OT_BUTTON, (CBYTE*)s_labels.back().c_str(), lang_idx);
    }

    if (pages > 1) {
        std::string page_label = std::string(LOC_own_menu(LOC_MENU_PAGE)) + " "
            + std::to_string(s_page + 1) + " / " + std::to_string(pages);
        s_labels.push_back(std::move(page_label));
        append_row(OT_BUTTON, (CBYTE*)s_labels.back().c_str(), 0);
    }

    append_row(OT_BUTTON, XLAT_str_ptr(X_CANCEL), FE_BACK);
    FRONTEND_recenter_menu();
}

static void populate_confirm_screen(void)
{
    const int total = total_languages();
    const int choice = (s_pending_choice >= 0 && s_pending_choice < total) ? s_pending_choice : 0;

    memset(menu_data, 0, sizeof(menu_data));
    menu_state.items = 0;
    s_labels.clear();
    s_labels.reserve(1);
    s_labels.push_back(language_label(choice));

    append_row(OT_LABEL, (CBYTE*)s_labels.back().c_str(), 0);
    append_row(OT_LABEL, LOC_own_menu(LOC_MENU_RESTART_NOTE), 0);
    append_row(OT_BUTTON, LOC_own_menu(LOC_MENU_APPLY_RESTART), 0);
    append_row(OT_BUTTON, XLAT_str_ptr(X_CANCEL), FE_BACK);

    menu_state.selected = 2; // Apply and restart
    FRONTEND_recenter_menu();
}

static void save_choice(int lang_idx)
{
    const char* value = (lang_idx > 0 && lang_idx <= LOC_mod_count()) ? LOC_mod_name(lang_idx - 1) : "";
    OC_CONFIG_set_string(LOC_CONFIG_SECTION, LOC_CONFIG_KEY, value);
}

void LOC_language_menu_add(void)
{
    if (!g_feature_flags.ext_localization_mods)
        return;
    if (!menu_state.items || menu_state.items + 1 > LOC_MENU_DATA_ROWS)
        return;

    // Insert Language right before the last item (Okay) on the Options screen.
    const int insert_idx = menu_state.items - 1;
    menu_data[insert_idx + 1] = menu_data[insert_idx];
    MenuData& row = menu_data[insert_idx];
    memset(&row, 0, sizeof(row));
    row.Type = OT_BUTTON;
    row.Label = LOC_own_menu(LOC_MENU_LABEL);
    row.Data = FE_CONFIG_LANGUAGE;
    row.X = centred_x(row.Label);
    menu_state.items++;
}

void LOC_language_menu_on_mode(SBYTE mode, bool bDoTransition)
{
    if (!g_feature_flags.ext_localization_mods)
        return;

    if (bDoTransition)
        FRONTEND_init_xition();

    menu_state.title = LOC_own_menu(LOC_MENU_LABEL);

    if (mode == FE_CONFIG_LANGUAGE) {
        const int mods = LOC_mod_count();
        const int total = 1 + mods;
        const int per_page = page_size_for(total);

        if (!s_returning_from_confirm) {
            const int chosen = stored_choice(mods);
            s_page = chosen / per_page;
            populate_language_page();
            const int row_idx = chosen % per_page;
            menu_state.selected = (row_idx < menu_state.items) ? row_idx : 0;
        } else {
            s_returning_from_confirm = false;
            populate_language_page();
            if (menu_state.selected >= menu_state.items)
                menu_state.selected = menu_state.items - 1;
        }
    } else if (mode == FE_CONFIG_LANGUAGE_CONFIRM) {
        populate_confirm_screen();
    }
}

static void switch_page(int delta)
{
    const int total = total_languages();
    const int pages = page_count_for(total);
    if (pages <= 1)
        return;

    const int old_cancel_row = menu_state.items - 1;
    const int old_page_row = old_cancel_row - 1;
    const int old_sel = menu_state.selected;

    s_page = (s_page + delta + pages) % pages;
    populate_language_page();

    const int new_cancel_row = menu_state.items - 1;
    const int new_page_row = new_cancel_row - 1;
    const int new_lang_count = new_page_row;

    if (old_sel == old_cancel_row) {
        menu_state.selected = new_cancel_row;
    } else if (old_sel == old_page_row) {
        menu_state.selected = new_page_row;
    } else {
        menu_state.selected = std::min(old_sel, std::max(0, new_lang_count - 1));
    }

    MFX_play_stereo(1, S_MENU_CLICK_START, MFX_REPLACE);
}

bool LOC_language_menu_handle_input(SLONG input, UBYTE any_button, UBYTE* out_res)
{
    if (!g_feature_flags.ext_localization_mods)
        return false;

    const SBYTE mode = menu_state.mode;
    if (mode != FE_CONFIG_LANGUAGE && mode != FE_CONFIG_LANGUAGE_CONFIRM)
        return false;

    if (out_res)
        *out_res = 0;

    const bool confirm = input_key_just_pressed(ACT_MENU_CONFIRM_1_KKEY)
        || input_key_just_pressed(ACT_MENU_CONFIRM_2_KKEY)
        || input_key_just_pressed(ACT_MENU_CONFIRM_3_KKEY)
        || (any_button != 0);
    const bool cancel = input_key_just_pressed(ACT_MENU_CANCEL_KKEY)
        || ((input & INPUT_MASK_CANCEL) != 0);

    if (mode == FE_CONFIG_LANGUAGE) {
        if ((fade_mode & 3) == 2)
            return false; // transition out already running

        const int total = total_languages();
        const int pages = page_count_for(total);
        const int cancel_row = menu_state.items - 1;
        const int page_row = (pages > 1) ? (cancel_row - 1) : -1;
        const int lang_count = (pages > 1) ? page_row : cancel_row;

        if (pages > 1) {
            if (input & INPUT_MASK_LEFT) {
                switch_page(-1);
                return true;
            }
            if (input & INPUT_MASK_RIGHT) {
                switch_page(+1);
                return true;
            }
        }

        if (!confirm)
            return false;

        if (menu_state.selected == cancel_row)
            return false; // let FRONTEND_input handle Cancel (FE_BACK)

        if (page_row >= 0 && menu_state.selected == page_row) {
            switch_page(+1);
            return true;
        }

        if (menu_state.selected < lang_count) {
            const int lang_idx = (int)menu_data[menu_state.selected].Data;
            MFX_play_stereo(0, S_MENU_CLICK_END, MFX_REPLACE);
            FRONTEND_stop_xition();
            FRONTEND_kibble_flurry();

            if (lang_idx == active_choice(LOC_mod_count())) {
                // Already running in this language: sync config and return without restart.
                save_choice(lang_idx);
                menu_mode_queued = FE_BACK;
                fade_mode = 2 | 4;
            } else {
                s_pending_choice = lang_idx;
                menu_mode_queued = FE_CONFIG_LANGUAGE_CONFIRM;
                fade_mode = 2;
            }
            return true;
        }
        return false;
    }

    // FE_CONFIG_LANGUAGE_CONFIRM
    if (cancel) {
        if ((fade_mode & 3) != 2)
            s_returning_from_confirm = true;
        return false; // let FRONTEND_input handle Esc -> FE_BACK
    }

    if ((fade_mode & 3) == 2 || !confirm)
        return false;

    if (menu_state.selected == 2) {
        // Apply and restart
        MFX_play_stereo(0, S_MENU_CLICK_END, MFX_REPLACE);
        FRONTEND_stop_xition();
        save_choice(s_pending_choice);
        HOST_request_restart();
        if (out_res)
            *out_res = (UBYTE)FE_NO_REALLY_QUIT;
        return true;
    }

    if (menu_state.selected == 3) {
        // Cancel -> back to language list
        s_returning_from_confirm = true;
        return false; // let FRONTEND_input handle OT_BUTTON Data=FE_BACK
    }

    return false;
}
