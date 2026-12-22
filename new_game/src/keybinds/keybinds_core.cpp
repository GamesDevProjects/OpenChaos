// Unified Keyboard & Mouse (KBM) Keybinding Module — core implementation.
// See keybinds.h for public API and design overview.

#include "keybinds/keybinds.h"

#include "engine/input/gamepad_globals.h" // active_input_device, INPUT_DEVICE_KEYBOARD_MOUSE
#include "engine/input/input_frame.h" // input_key_*, input_mouse_btn_*, INPUT_MBTN_COUNT
#include "engine/input/mouse_capture.h" // mouse_capture_sync_scheme
#include "engine/io/oc_config.h" // OC_CONFIG_get_string, OC_CONFIG_set_string
#include "game/action_map/input_codes.h" // KKEY_*, MBTN_*
#include "localization/localization.h" // LOC_own

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

// Valid DirectInput Set 1 scancode range stored in KbmBind::code (0 = none).
constexpr int KEYBINDS_SCANCODE_MIN = 1;
constexpr int KEYBINDS_SCANCODE_MAX = 255;

// Scratch buffer size for fallback formatting of an unknown scancode ("Key 0xNN").
constexpr size_t UNKNOWN_KEY_LABEL_BUF_SIZE = 16;

// Config section names and keys in OpenChaos.config.json.
constexpr const char* CFG_SEC_CONTROLS = "controls";
constexpr const char* CFG_KEY_SCHEME = "scheme";
constexpr const char* CFG_SEC_MODERN = "keybinds_modern";
constexpr const char* CFG_SEC_CLASSIC = "keybinds_classic";
constexpr const char* SCHEME_TOKEN_MODERN = "modern";
constexpr const char* SCHEME_TOKEN_CLASSIC = "classic";
constexpr const char* BIND_TOKEN_NONE = "NONE";

// ---------------------------------------------------------------------------
// Scancode / mouse-button token & FONT2D-safe display tables
// ---------------------------------------------------------------------------

struct KeyEntry {
    int code;
    const char* token; // Canonical JSON token (e.g. "KKEY_LSHIFT")
    const char* alias; // Optional alternate JSON token (e.g. "KKEY_LEFT_SHIFT")
    const char* label; // Compact FONT2D-safe label (only chars present in FONT2D)
};

// Every scancode emitted by sdl3_bridge.cpp::sdl_to_game_scancode().
// Note: FONT2D_punct lacks backtick (`), tilde (~), and pipe (|), so KKEY_GRAVE
// displays as "Tilde" and KKEY_NONUSBACKSLASH displays as "<>".
constexpr KeyEntry k_key_table[] = {
    { KKEY_ESCAPE, "KKEY_ESCAPE", nullptr, "Esc" },
    { KKEY_1, "KKEY_1", nullptr, "1" },
    { KKEY_2, "KKEY_2", nullptr, "2" },
    { KKEY_3, "KKEY_3", nullptr, "3" },
    { KKEY_4, "KKEY_4", nullptr, "4" },
    { KKEY_5, "KKEY_5", nullptr, "5" },
    { KKEY_6, "KKEY_6", nullptr, "6" },
    { KKEY_7, "KKEY_7", nullptr, "7" },
    { KKEY_8, "KKEY_8", nullptr, "8" },
    { KKEY_9, "KKEY_9", nullptr, "9" },
    { KKEY_0, "KKEY_0", nullptr, "0" },
    { KKEY_MINUS, "KKEY_MINUS", nullptr, "-" },
    { KKEY_EQUALS, "KKEY_EQUALS", nullptr, "=" },
    { KKEY_BACKSPACE, "KKEY_BACKSPACE", nullptr, "Bksp" },

    { KKEY_TAB, "KKEY_TAB", nullptr, "Tab" },
    { KKEY_Q, "KKEY_Q", nullptr, "Q" },
    { KKEY_W, "KKEY_W", nullptr, "W" },
    { KKEY_E, "KKEY_E", nullptr, "E" },
    { KKEY_R, "KKEY_R", nullptr, "R" },
    { KKEY_T, "KKEY_T", nullptr, "T" },
    { KKEY_Y, "KKEY_Y", nullptr, "Y" },
    { KKEY_U, "KKEY_U", nullptr, "U" },
    { KKEY_I, "KKEY_I", nullptr, "I" },
    { KKEY_O, "KKEY_O", nullptr, "O" },
    { KKEY_P, "KKEY_P", nullptr, "P" },
    { KKEY_LEFT_BRACKET, "KKEY_LEFT_BRACKET", nullptr, "[" },
    { KKEY_RIGHT_BRACKET, "KKEY_RIGHT_BRACKET", nullptr, "]" },
    { KKEY_ENTER, "KKEY_ENTER", nullptr, "Enter" },

    { KKEY_LEFT_CONTROL, "KKEY_LCTRL", "KKEY_LEFT_CONTROL", "L-Ctrl" },
    { KKEY_CAPS_LOCK, "KKEY_CAPS_LOCK", nullptr, "Caps" },
    { KKEY_A, "KKEY_A", nullptr, "A" },
    { KKEY_S, "KKEY_S", nullptr, "S" },
    { KKEY_D, "KKEY_D", nullptr, "D" },
    { KKEY_F, "KKEY_F", nullptr, "F" },
    { KKEY_G, "KKEY_G", nullptr, "G" },
    { KKEY_H, "KKEY_H", nullptr, "H" },
    { KKEY_J, "KKEY_J", nullptr, "J" },
    { KKEY_K, "KKEY_K", nullptr, "K" },
    { KKEY_L, "KKEY_L", nullptr, "L" },
    { KKEY_SEMICOLON, "KKEY_SEMICOLON", nullptr, ";" },
    { KKEY_APOSTROPHE, "KKEY_APOSTROPHE", nullptr, "'" },
    { KKEY_GRAVE, "KKEY_GRAVE", nullptr, "Tilde" },

    { KKEY_LEFT_SHIFT, "KKEY_LSHIFT", "KKEY_LEFT_SHIFT", "L-Shift" },
    { KKEY_BACKSLASH, "KKEY_BACKSLASH", nullptr, "\\" },
    { KKEY_NONUSBACKSLASH, "KKEY_NONUSBACKSLASH", nullptr, "<>" },
    { KKEY_Z, "KKEY_Z", nullptr, "Z" },
    { KKEY_X, "KKEY_X", nullptr, "X" },
    { KKEY_C, "KKEY_C", nullptr, "C" },
    { KKEY_V, "KKEY_V", nullptr, "V" },
    { KKEY_B, "KKEY_B", nullptr, "B" },
    { KKEY_N, "KKEY_N", nullptr, "N" },
    { KKEY_M, "KKEY_M", nullptr, "M" },
    { KKEY_COMMA, "KKEY_COMMA", nullptr, "," },
    { KKEY_PERIOD, "KKEY_PERIOD", nullptr, "." },
    { KKEY_SLASH, "KKEY_SLASH", nullptr, "/" },
    { KKEY_RIGHT_SHIFT, "KKEY_RSHIFT", "KKEY_RIGHT_SHIFT", "R-Shift" },
    { KKEY_LEFT_ALT, "KKEY_LALT", "KKEY_LEFT_ALT", "L-Alt" },
    { KKEY_SPACE, "KKEY_SPACE", nullptr, "Space" },
    { KKEY_RIGHT_ALT, "KKEY_RALT", "KKEY_RIGHT_ALT", "R-Alt" },
    { KKEY_RIGHT_CONTROL, "KKEY_RCTRL", "KKEY_RIGHT_CONTROL", "R-Ctrl" },

    { KKEY_F1, "KKEY_F1", nullptr, "F1" },
    { KKEY_F2, "KKEY_F2", nullptr, "F2" },
    { KKEY_F3, "KKEY_F3", nullptr, "F3" },
    { KKEY_F4, "KKEY_F4", nullptr, "F4" },
    { KKEY_F5, "KKEY_F5", nullptr, "F5" },
    { KKEY_F6, "KKEY_F6", nullptr, "F6" },
    { KKEY_F7, "KKEY_F7", nullptr, "F7" },
    { KKEY_F8, "KKEY_F8", nullptr, "F8" },
    { KKEY_F9, "KKEY_F9", nullptr, "F9" },
    { KKEY_F10, "KKEY_F10", nullptr, "F10" },
    { KKEY_F11, "KKEY_F11", nullptr, "F11" },
    { KKEY_F12, "KKEY_F12", nullptr, "F12" },

    { KKEY_PRINT_SCREEN, "KKEY_PRINT_SCREEN", nullptr, "PrtSc" },
    { KKEY_SCROLL_LOCK, "KKEY_SCROLL_LOCK", nullptr, "ScrLk" },

    { KKEY_INSERT, "KKEY_INSERT", nullptr, "Ins" },
    { KKEY_HOME, "KKEY_HOME", nullptr, "Home" },
    { KKEY_PAGE_UP, "KKEY_PAGE_UP", nullptr, "PgUp" },
    { KKEY_DELETE, "KKEY_DELETE", nullptr, "Del" },
    { KKEY_END, "KKEY_END", nullptr, "End" },
    { KKEY_PAGE_DOWN, "KKEY_PAGE_DOWN", nullptr, "PgDn" },

    { KKEY_LEFT, "KKEY_LEFT", nullptr, "Left" },
    { KKEY_UP, "KKEY_UP", nullptr, "Up" },
    { KKEY_RIGHT, "KKEY_RIGHT", nullptr, "Right" },
    { KKEY_DOWN, "KKEY_DOWN", nullptr, "Down" },

    { KKEY_NUM_LOCK, "KKEY_NUM_LOCK", nullptr, "NumLk" },
    { KKEY_NUMPAD_SLASH, "KKEY_NUMPAD_SLASH", nullptr, "Num /" },
    { KKEY_NUMPAD_ASTERISK, "KKEY_NUMPAD_ASTERISK", nullptr, "Num *" },
    { KKEY_NUMPAD_MINUS, "KKEY_NUMPAD_MINUS", nullptr, "Num -" },
    { KKEY_NUMPAD_7, "KKEY_NUMPAD_7", nullptr, "Num 7" },
    { KKEY_NUMPAD_8, "KKEY_NUMPAD_8", nullptr, "Num 8" },
    { KKEY_NUMPAD_9, "KKEY_NUMPAD_9", nullptr, "Num 9" },
    { KKEY_NUMPAD_PLUS, "KKEY_NUMPAD_PLUS", nullptr, "Num +" },
    { KKEY_NUMPAD_4, "KKEY_NUMPAD_4", nullptr, "Num 4" },
    { KKEY_NUMPAD_5, "KKEY_NUMPAD_5", nullptr, "Num 5" },
    { KKEY_NUMPAD_6, "KKEY_NUMPAD_6", nullptr, "Num 6" },
    { KKEY_NUMPAD_1, "KKEY_NUMPAD_1", nullptr, "Num 1" },
    { KKEY_NUMPAD_2, "KKEY_NUMPAD_2", nullptr, "Num 2" },
    { KKEY_NUMPAD_3, "KKEY_NUMPAD_3", nullptr, "Num 3" },
    { KKEY_NUMPAD_ENTER, "KKEY_NUMPAD_ENTER", nullptr, "Num Ent" },
    { KKEY_NUMPAD_0, "KKEY_NUMPAD_0", nullptr, "Num 0" },
    { KKEY_NUMPAD_PERIOD, "KKEY_NUMPAD_PERIOD", nullptr, "Num ." },
};

struct MouseBtnEntry {
    int code;
    const char* token;
    const char* label;
};

constexpr MouseBtnEntry k_mbtn_table[INPUT_MBTN_COUNT] = {
    { MBTN_LEFT, "MBTN_LEFT", "LMB" },
    { MBTN_MIDDLE, "MBTN_MIDDLE", "MMB" },
    { MBTN_RIGHT, "MBTN_RIGHT", "RMB" },
    { MBTN_X1, "MBTN_X1", "Mouse 4" },
    { MBTN_X2, "MBTN_X2", "Mouse 5" },
};

// ---------------------------------------------------------------------------
// Modern (24) and Classic (16) default bindings & metadata tables
// ---------------------------------------------------------------------------

constexpr KbmBind k_modern_defaults[KB_MOD_COUNT] = {
    // On-Foot (18)
    { KBM_BIND_KEY, KKEY_W }, // KB_MOD_FOOT_MOVE_FORWARD
    { KBM_BIND_KEY, KKEY_S }, // KB_MOD_FOOT_MOVE_BACKWARD
    { KBM_BIND_KEY, KKEY_A }, // KB_MOD_FOOT_MOVE_LEFT
    { KBM_BIND_KEY, KKEY_D }, // KB_MOD_FOOT_MOVE_RIGHT
    { KBM_BIND_KEY, KKEY_SPACE }, // KB_MOD_FOOT_JUMP
    { KBM_BIND_KEY, KKEY_LEFT_SHIFT }, // KB_MOD_FOOT_SPRINT
    { KBM_BIND_KEY, KKEY_C }, // KB_MOD_FOOT_STEALTH
    { KBM_BIND_KEY, KKEY_F }, // KB_MOD_FOOT_USE
    { KBM_BIND_KEY, KKEY_LEFT_CONTROL }, // KB_MOD_FOOT_TACTICAL
    { KBM_BIND_KEY, KKEY_E }, // KB_MOD_FOOT_AIM
    { KBM_BIND_MBTN, MBTN_LEFT }, // KB_MOD_FOOT_PUNCH
    { KBM_BIND_MBTN, MBTN_RIGHT }, // KB_MOD_FOOT_KICK
    { KBM_BIND_MBTN, MBTN_MIDDLE }, // KB_MOD_FOOT_WEAPON_NEXT
    { KBM_BIND_KEY, KKEY_1 }, // KB_MOD_FOOT_WEAPON_PISTOL
    { KBM_BIND_KEY, KKEY_2 }, // KB_MOD_FOOT_WEAPON_M16
    { KBM_BIND_KEY, KKEY_3 }, // KB_MOD_FOOT_WEAPON_SHOTGUN
    { KBM_BIND_KEY, KKEY_4 }, // KB_MOD_FOOT_WEAPON_GRENADE
    { KBM_BIND_KEY, KKEY_GRAVE }, // KB_MOD_FOOT_WEAPON_MELEE

    // In-Vehicle (6)
    { KBM_BIND_KEY, KKEY_W }, // KB_MOD_CAR_ACCEL
    { KBM_BIND_KEY, KKEY_S }, // KB_MOD_CAR_REVERSE
    { KBM_BIND_KEY, KKEY_A }, // KB_MOD_CAR_STEER_LEFT
    { KBM_BIND_KEY, KKEY_D }, // KB_MOD_CAR_STEER_RIGHT
    { KBM_BIND_KEY, KKEY_SPACE }, // KB_MOD_CAR_BRAKE
    { KBM_BIND_KEY, KKEY_E }, // KB_MOD_CAR_SIREN
};

constexpr KeybindActionInfo k_modern_info[KB_MOD_COUNT] = {
    // On-Foot (18)
    { "foot_move_forward", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_ls_v", nullptr, "ps_ls_v", nullptr },
    { "foot_move_backward", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_ls_v", nullptr, "ps_ls_v", nullptr },
    { "foot_move_left", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_ls_h", nullptr, "ps_ls_h", nullptr },
    { "foot_move_right", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_ls_h", nullptr, "ps_ls_h", nullptr },
    { "foot_jump", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_a", nullptr, "ps_cross", nullptr },
    { "foot_sprint", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_b", nullptr, "ps_circle", nullptr },
    { "foot_stealth", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_y", nullptr, "ps_triangle", nullptr },
    { "foot_use", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_x", nullptr, "ps_square", nullptr },
    { "foot_tactical", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_lt", nullptr, "ps_l2", nullptr },
    { "foot_aim", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_lb", nullptr, "ps_l1", nullptr },
    { "foot_punch", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_rt", nullptr, "ps_r2", nullptr },
    { "foot_kick", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_rb", nullptr, "ps_r1", nullptr },
    { "foot_weapon_next", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_rs_press", nullptr, "ps_r3", nullptr },
    { "foot_weapon_pistol", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_dpad_up", nullptr, "ps_dpad_up", nullptr },
    { "foot_weapon_m16", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_dpad_left", nullptr, "ps_dpad_left", nullptr },
    { "foot_weapon_shotgun", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_dpad_right", nullptr, "ps_dpad_right", nullptr },
    { "foot_weapon_grenade", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_dpad_up", "xb_dpad_right", "ps_dpad_up", "ps_dpad_right" },
    { "foot_weapon_melee", KEYBIND_CTX_MODERN_FOOT, KEYBIND_SEC_MODERN_FOOT, "xb_dpad_down", nullptr, "ps_dpad_down", nullptr },

    // In-Vehicle (6)
    { "car_accel", KEYBIND_CTX_MODERN_CAR, KEYBIND_SEC_MODERN_CAR, "xb_rt", nullptr, "ps_r2", nullptr },
    { "car_reverse", KEYBIND_CTX_MODERN_CAR, KEYBIND_SEC_MODERN_CAR, "xb_lt", nullptr, "ps_l2", nullptr },
    { "car_steer_left", KEYBIND_CTX_MODERN_CAR, KEYBIND_SEC_MODERN_CAR, "xb_ls_h", nullptr, "ps_ls_h", nullptr },
    { "car_steer_right", KEYBIND_CTX_MODERN_CAR, KEYBIND_SEC_MODERN_CAR, "xb_ls_h", nullptr, "ps_ls_h", nullptr },
    { "car_brake", KEYBIND_CTX_MODERN_CAR, KEYBIND_SEC_MODERN_CAR, "xb_lb", nullptr, "ps_l1", nullptr },
    { "car_siren", KEYBIND_CTX_MODERN_CAR, KEYBIND_SEC_MODERN_CAR, "xb_y", nullptr, "ps_triangle", nullptr },
};

constexpr KbmBind k_classic_defaults[KB_CLS_COUNT] = {
    // Classic Controls 1999 (10)
    { KBM_BIND_KEY, KKEY_UP }, // KB_CLS_MOVE_FORWARD
    { KBM_BIND_KEY, KKEY_DOWN }, // KB_CLS_MOVE_BACKWARD
    { KBM_BIND_KEY, KKEY_LEFT }, // KB_CLS_TURN_LEFT
    { KBM_BIND_KEY, KKEY_RIGHT }, // KB_CLS_TURN_RIGHT
    { KBM_BIND_KEY, KKEY_Z }, // KB_CLS_PUNCH
    { KBM_BIND_KEY, KKEY_X }, // KB_CLS_KICK
    { KBM_BIND_KEY, KKEY_C }, // KB_CLS_ACTION
    { KBM_BIND_KEY, KKEY_SPACE }, // KB_CLS_JUMP
    { KBM_BIND_KEY, KKEY_ENTER }, // KB_CLS_INVENTORY
    { KBM_BIND_KEY, KKEY_A }, // KB_CLS_FIRST_PERSON

    // Camera (6)
    { KBM_BIND_KEY, KKEY_END }, // KB_CLS_CAM_BEHIND
    { KBM_BIND_KEY, KKEY_DELETE }, // KB_CLS_CAM_LEFT
    { KBM_BIND_KEY, KKEY_PAGE_DOWN }, // KB_CLS_CAM_RIGHT
    { KBM_BIND_KEY, KKEY_F5 }, // KB_CLS_CAM_VIEW_1
    { KBM_BIND_KEY, KKEY_F6 }, // KB_CLS_CAM_VIEW_2
    { KBM_BIND_KEY, KKEY_F7 }, // KB_CLS_CAM_VIEW_3
};

constexpr KeybindActionInfo k_classic_info[KB_CLS_COUNT] = {
    // Classic Controls 1999 (10)
    { "move_forward", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_ls_v", nullptr, "ps_ls_v", nullptr },
    { "move_backward", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_ls_v", nullptr, "ps_ls_v", nullptr },
    { "turn_left", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_ls_h", nullptr, "ps_ls_h", nullptr },
    { "turn_right", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_ls_h", nullptr, "ps_ls_h", nullptr },
    { "punch", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_rt", nullptr, "ps_r2", nullptr },
    { "kick", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_rb", nullptr, "ps_r1", nullptr },
    { "action", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_x", nullptr, "ps_square", nullptr },
    { "jump", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_a", nullptr, "ps_cross", nullptr },
    { "inventory", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_rs_press", nullptr, "ps_r3", nullptr },
    { "first_person", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CORE, "xb_lb", nullptr, "ps_l1", nullptr },

    // Camera (6)
    { "cam_behind", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CAMERA, nullptr, nullptr, nullptr, nullptr },
    { "cam_left", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CAMERA, nullptr, nullptr, nullptr, nullptr },
    { "cam_right", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CAMERA, nullptr, nullptr, nullptr, nullptr },
    { "cam_view_1", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CAMERA, nullptr, nullptr, nullptr, nullptr },
    { "cam_view_2", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CAMERA, nullptr, nullptr, nullptr, nullptr },
    { "cam_view_3", KEYBIND_CTX_CLASSIC, KEYBIND_SEC_CLASSIC_CAMERA, nullptr, nullptr, nullptr, nullptr },
};

static_assert(KB_MOD_COUNT == 24, "Modern action catalog must have 24 actions (18 On-Foot + 6 In-Vehicle)");
static_assert(KB_CLS_COUNT == 16, "Classic action catalog must have 16 actions (10 Core + 6 Camera)");

// ---------------------------------------------------------------------------
// Runtime state
// ---------------------------------------------------------------------------

bool s_loaded = false;
ControlScheme s_scheme = CONTROL_SCHEME_MODERN;
KbmBind s_modern_binds[KB_MOD_COUNT];
KbmBind s_classic_binds[KB_CLS_COUNT];

bool ascii_iequals(const char* a, const char* b)
{
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (std::tolower((unsigned char)*a) != std::tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

const KeyEntry* find_key_by_code(int code)
{
    for (const auto& entry : k_key_table) {
        if (entry.code == code)
            return &entry;
    }
    return nullptr;
}

const KeyEntry* find_key_by_token(const char* token)
{
    if (!token || !token[0])
        return nullptr;
    for (const auto& entry : k_key_table) {
        if (ascii_iequals(token, entry.token)
            || (entry.alias && ascii_iequals(token, entry.alias))) {
            return &entry;
        }
    }
    return nullptr;
}

const MouseBtnEntry* find_mbtn_by_code(int code)
{
    if (code < 0 || code >= INPUT_MBTN_COUNT)
        return nullptr;
    return &k_mbtn_table[code];
}

const MouseBtnEntry* find_mbtn_by_token(const char* token)
{
    if (!token || !token[0])
        return nullptr;
    for (const auto& entry : k_mbtn_table) {
        if (ascii_iequals(token, entry.token))
            return &entry;
    }
    return nullptr;
}

bool modern_index_valid(ModernAction action)
{
    return action >= 0 && action < KB_MOD_COUNT;
}

bool classic_index_valid(ClassicAction action)
{
    return action >= 0 && action < KB_CLS_COUNT;
}

bool is_bind_valid_for_scheme(KbmBind bind, bool allow_mouse)
{
    switch (bind.kind) {
    case KBM_BIND_NONE:
        return true;
    case KBM_BIND_KEY:
        return !KEYBINDS_is_reserved_key(bind.code) && find_key_by_code(bind.code) != nullptr;
    case KBM_BIND_MBTN:
        return allow_mouse && find_mbtn_by_code(bind.code) != nullptr;
    default:
        return false;
    }
}

void ensure_loaded()
{
    if (!s_loaded)
        KEYBINDS_init();
}

void release_scheme_binds(ControlScheme scheme)
{
    if (scheme == CONTROL_SCHEME_CLASSIC) {
        for (int i = 0; i < KB_CLS_COUNT; ++i)
            KEYBINDS_bind_force_release(s_classic_binds[i]);
    } else {
        for (int i = 0; i < KB_MOD_COUNT; ++i)
            KEYBINDS_bind_force_release(s_modern_binds[i]);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Lifecycle & scheme control
// ---------------------------------------------------------------------------

void KEYBINDS_init(void)
{
    s_loaded = true;

    const std::string scheme_str = OC_CONFIG_get_string(CFG_SEC_CONTROLS, CFG_KEY_SCHEME, SCHEME_TOKEN_MODERN);
    if (ascii_iequals(scheme_str.c_str(), SCHEME_TOKEN_CLASSIC)) {
        s_scheme = CONTROL_SCHEME_CLASSIC;
    } else if (ascii_iequals(scheme_str.c_str(), SCHEME_TOKEN_MODERN)) {
        s_scheme = CONTROL_SCHEME_MODERN;
    } else {
        fprintf(stderr, "keybinds: invalid controls.scheme \"%s\", falling back to \"%s\"\n",
            scheme_str.c_str(), SCHEME_TOKEN_MODERN);
        s_scheme = CONTROL_SCHEME_MODERN;
    }

    for (int i = 0; i < KB_MOD_COUNT; ++i) {
        const KbmBind def_bind = k_modern_defaults[i];
        const char* def_tok = KEYBINDS_bind_to_token(def_bind);
        const std::string tok = OC_CONFIG_get_string(CFG_SEC_MODERN, k_modern_info[i].config_key, def_tok);
        KbmBind parsed = KBM_none();
        if (KEYBINDS_bind_from_token(tok.c_str(), &parsed) && is_bind_valid_for_scheme(parsed, /*allow_mouse=*/true)) {
            s_modern_binds[i] = parsed;
        } else {
            fprintf(stderr, "keybinds: invalid modern bind %s=\"%s\", falling back to %s\n",
                k_modern_info[i].config_key, tok.c_str(), def_tok);
            s_modern_binds[i] = def_bind;
        }
    }

    for (int i = 0; i < KB_CLS_COUNT; ++i) {
        const KbmBind def_bind = k_classic_defaults[i];
        const char* def_tok = KEYBINDS_bind_to_token(def_bind);
        const std::string tok = OC_CONFIG_get_string(CFG_SEC_CLASSIC, k_classic_info[i].config_key, def_tok);
        KbmBind parsed = KBM_none();
        if (KEYBINDS_bind_from_token(tok.c_str(), &parsed) && is_bind_valid_for_scheme(parsed, /*allow_mouse=*/false)) {
            s_classic_binds[i] = parsed;
        } else {
            fprintf(stderr, "keybinds: invalid classic bind %s=\"%s\", falling back to %s\n",
                k_classic_info[i].config_key, tok.c_str(), def_tok);
            s_classic_binds[i] = def_bind;
        }
    }
}

ControlScheme KEYBINDS_get_scheme(void)
{
    ensure_loaded();
    return s_scheme;
}

void KEYBINDS_set_scheme(ControlScheme scheme)
{
    ensure_loaded();
    const ControlScheme normalized = (scheme == CONTROL_SCHEME_CLASSIC)
        ? CONTROL_SCHEME_CLASSIC
        : CONTROL_SCHEME_MODERN;

    // Release all gameplay bindings across both schemes so nothing leaks across a live toggle.
    KEYBINDS_release_all_gameplay();
    s_scheme = normalized;

    OC_CONFIG_set_string(CFG_SEC_CONTROLS, CFG_KEY_SCHEME,
        (s_scheme == CONTROL_SCHEME_CLASSIC) ? SCHEME_TOKEN_CLASSIC : SCHEME_TOKEN_MODERN);

    // Sync mouse capture immediately for live Pause Menu scheme switches.
    mouse_capture_sync_scheme();
}

bool KEYBINDS_is_classic_kbm_active(void)
{
    ensure_loaded();
    return s_scheme == CONTROL_SCHEME_CLASSIC
        && active_input_device == INPUT_DEVICE_KEYBOARD_MOUSE;
}

// ---------------------------------------------------------------------------
// Binding access, context-scoped swap & reset
// ---------------------------------------------------------------------------

KbmBind KEYBINDS_get_modern(ModernAction action)
{
    ensure_loaded();
    if (!modern_index_valid(action))
        return KBM_none();
    return s_modern_binds[action];
}

KbmBind KEYBINDS_get_modern_default(ModernAction action)
{
    if (!modern_index_valid(action))
        return KBM_none();
    return k_modern_defaults[action];
}

bool KEYBINDS_set_modern(ModernAction action, KbmBind bind, ModernAction* out_swapped)
{
    ensure_loaded();
    if (out_swapped)
        *out_swapped = KB_MOD_COUNT;
    if (!modern_index_valid(action))
        return false;
    if (!is_bind_valid_for_scheme(bind, /*allow_mouse=*/true))
        return false;

    const KbmBind old_bind = s_modern_binds[action];
    if (old_bind == bind)
        return true;

    if (bind.kind != KBM_BIND_NONE) {
        const KeybindContext ctx = k_modern_info[action].context;
        bool swapped_first = false;
        for (int i = 0; i < KB_MOD_COUNT; ++i) {
            if (i == action)
                continue;
            if (k_modern_info[i].context != ctx)
                continue;
            if (s_modern_binds[i] == bind) {
                s_modern_binds[i] = swapped_first ? KBM_none() : old_bind;
                if (!swapped_first) {
                    swapped_first = true;
                    if (out_swapped)
                        *out_swapped = static_cast<ModernAction>(i);
                }
                OC_CONFIG_set_string(CFG_SEC_MODERN, k_modern_info[i].config_key,
                    KEYBINDS_bind_to_token(s_modern_binds[i]));
            }
        }
    }

    s_modern_binds[action] = bind;
    OC_CONFIG_set_string(CFG_SEC_MODERN, k_modern_info[action].config_key,
        KEYBINDS_bind_to_token(bind));
    return true;
}

KbmBind KEYBINDS_get_classic(ClassicAction action)
{
    ensure_loaded();
    if (!classic_index_valid(action))
        return KBM_none();
    return s_classic_binds[action];
}

KbmBind KEYBINDS_get_classic_default(ClassicAction action)
{
    if (!classic_index_valid(action))
        return KBM_none();
    return k_classic_defaults[action];
}

bool KEYBINDS_set_classic(ClassicAction action, KbmBind bind, ClassicAction* out_swapped)
{
    ensure_loaded();
    if (out_swapped)
        *out_swapped = KB_CLS_COUNT;
    if (!classic_index_valid(action))
        return false;
    if (!is_bind_valid_for_scheme(bind, /*allow_mouse=*/false))
        return false;

    const KbmBind old_bind = s_classic_binds[action];
    if (old_bind == bind)
        return true;

    if (bind.kind != KBM_BIND_NONE) {
        const KeybindContext ctx = k_classic_info[action].context;
        bool swapped_first = false;
        for (int i = 0; i < KB_CLS_COUNT; ++i) {
            if (i == action)
                continue;
            if (k_classic_info[i].context != ctx)
                continue;
            if (s_classic_binds[i] == bind) {
                s_classic_binds[i] = swapped_first ? KBM_none() : old_bind;
                if (!swapped_first) {
                    swapped_first = true;
                    if (out_swapped)
                        *out_swapped = static_cast<ClassicAction>(i);
                }
                OC_CONFIG_set_string(CFG_SEC_CLASSIC, k_classic_info[i].config_key,
                    KEYBINDS_bind_to_token(s_classic_binds[i]));
            }
        }
    }

    s_classic_binds[action] = bind;
    OC_CONFIG_set_string(CFG_SEC_CLASSIC, k_classic_info[action].config_key,
        KEYBINDS_bind_to_token(bind));
    return true;
}

void KEYBINDS_reset_modern(void)
{
    ensure_loaded();
    for (int i = 0; i < KB_MOD_COUNT; ++i) {
        s_modern_binds[i] = k_modern_defaults[i];
        OC_CONFIG_set_string(CFG_SEC_MODERN, k_modern_info[i].config_key,
            KEYBINDS_bind_to_token(s_modern_binds[i]));
    }
}

void KEYBINDS_reset_classic(void)
{
    ensure_loaded();
    for (int i = 0; i < KB_CLS_COUNT; ++i) {
        s_classic_binds[i] = k_classic_defaults[i];
        OC_CONFIG_set_string(CFG_SEC_CLASSIC, k_classic_info[i].config_key,
            KEYBINDS_bind_to_token(s_classic_binds[i]));
    }
}

void KEYBINDS_reset_active_scheme(void)
{
    ensure_loaded();
    if (s_scheme == CONTROL_SCHEME_CLASSIC)
        KEYBINDS_reset_classic();
    else
        KEYBINDS_reset_modern();
}

// ---------------------------------------------------------------------------
// Unified runtime input queries
// ---------------------------------------------------------------------------

bool KEYBINDS_bind_held(KbmBind bind)
{
    switch (bind.kind) {
    case KBM_BIND_KEY:
        return input_key_held(bind.code);
    case KBM_BIND_MBTN:
        return input_mouse_btn_held(bind.code);
    case KBM_BIND_NONE:
    default:
        return false;
    }
}

bool KEYBINDS_bind_just_pressed(KbmBind bind)
{
    switch (bind.kind) {
    case KBM_BIND_KEY:
        return input_key_just_pressed(bind.code);
    case KBM_BIND_MBTN:
        return input_mouse_btn_just_pressed(bind.code);
    case KBM_BIND_NONE:
    default:
        return false;
    }
}

bool KEYBINDS_bind_press_pending(KbmBind bind)
{
    switch (bind.kind) {
    case KBM_BIND_KEY:
        return input_key_press_pending(bind.code);
    case KBM_BIND_MBTN:
        return input_mouse_btn_press_pending(bind.code);
    case KBM_BIND_NONE:
    default:
        return false;
    }
}

void KEYBINDS_bind_consume(KbmBind bind)
{
    switch (bind.kind) {
    case KBM_BIND_KEY:
        input_key_consume(bind.code);
        break;
    case KBM_BIND_MBTN:
        input_mouse_btn_consume(bind.code);
        break;
    case KBM_BIND_NONE:
    default:
        break;
    }
}

void KEYBINDS_bind_force_release(KbmBind bind)
{
    switch (bind.kind) {
    case KBM_BIND_KEY:
        input_key_force_release(bind.code);
        break;
    case KBM_BIND_MBTN:
        input_mouse_btn_force_release(bind.code);
        break;
    case KBM_BIND_NONE:
    default:
        break;
    }
}

bool KEYBINDS_modern_held(ModernAction action)
{
    return KEYBINDS_bind_held(KEYBINDS_get_modern(action));
}

bool KEYBINDS_modern_just_pressed(ModernAction action)
{
    return KEYBINDS_bind_just_pressed(KEYBINDS_get_modern(action));
}

bool KEYBINDS_modern_press_pending(ModernAction action)
{
    return KEYBINDS_bind_press_pending(KEYBINDS_get_modern(action));
}

void KEYBINDS_modern_consume(ModernAction action)
{
    KEYBINDS_bind_consume(KEYBINDS_get_modern(action));
}

bool KEYBINDS_classic_held(ClassicAction action)
{
    return KEYBINDS_bind_held(KEYBINDS_get_classic(action));
}

bool KEYBINDS_classic_just_pressed(ClassicAction action)
{
    return KEYBINDS_bind_just_pressed(KEYBINDS_get_classic(action));
}

bool KEYBINDS_classic_press_pending(ClassicAction action)
{
    return KEYBINDS_bind_press_pending(KEYBINDS_get_classic(action));
}

void KEYBINDS_classic_consume(ClassicAction action)
{
    KEYBINDS_bind_consume(KEYBINDS_get_classic(action));
}

void KEYBINDS_release_all_gameplay(void)
{
    ensure_loaded();
    release_scheme_binds(CONTROL_SCHEME_MODERN);
    release_scheme_binds(CONTROL_SCHEME_CLASSIC);
}

// ---------------------------------------------------------------------------
// Validation, token serialization & FONT2D-safe display names
// ---------------------------------------------------------------------------

bool KEYBINDS_is_reserved_key(int kkey)
{
    if (kkey < KEYBINDS_SCANCODE_MIN || kkey > KEYBINDS_SCANCODE_MAX)
        return true;
    return kkey == KKEY_ESCAPE || kkey == KKEY_F1;
}

const char* KEYBINDS_format_bind(KbmBind bind)
{
    switch (bind.kind) {
    case KBM_BIND_NONE:
        return "---";
    case KBM_BIND_KEY: {
        const KeyEntry* entry = find_key_by_code(bind.code);
        if (entry)
            return entry->label;
        static char s_unknown_key[UNKNOWN_KEY_LABEL_BUF_SIZE];
        snprintf(s_unknown_key, sizeof(s_unknown_key), "Key 0x%02X", bind.code & 0xFF);
        return s_unknown_key;
    }
    case KBM_BIND_MBTN: {
        const MouseBtnEntry* entry = find_mbtn_by_code(bind.code);
        return entry ? entry->label : "Mouse ?";
    }
    default:
        return "---";
    }
}

const char* KEYBINDS_bind_to_token(KbmBind bind)
{
    switch (bind.kind) {
    case KBM_BIND_NONE:
        return BIND_TOKEN_NONE;
    case KBM_BIND_KEY: {
        const KeyEntry* entry = find_key_by_code(bind.code);
        return entry ? entry->token : BIND_TOKEN_NONE;
    }
    case KBM_BIND_MBTN: {
        const MouseBtnEntry* entry = find_mbtn_by_code(bind.code);
        return entry ? entry->token : BIND_TOKEN_NONE;
    }
    default:
        return BIND_TOKEN_NONE;
    }
}

bool KEYBINDS_bind_from_token(const char* token, KbmBind* out_bind)
{
    if (!token || !token[0] || !out_bind)
        return false;

    if (ascii_iequals(token, BIND_TOKEN_NONE)) {
        *out_bind = KBM_none();
        return true;
    }
    if (const KeyEntry* key = find_key_by_token(token)) {
        *out_bind = KBM_key(key->code);
        return true;
    }
    if (const MouseBtnEntry* btn = find_mbtn_by_token(token)) {
        *out_bind = KBM_mbtn(btn->code);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Metadata & localized UI strings (static literals routed through LOC_own())
// ---------------------------------------------------------------------------

const KeybindActionInfo& KEYBINDS_modern_info(ModernAction action)
{
    if (!modern_index_valid(action))
        return k_modern_info[0];
    return k_modern_info[action];
}

const KeybindActionInfo& KEYBINDS_classic_info(ClassicAction action)
{
    if (!classic_index_valid(action))
        return k_classic_info[0];
    return k_classic_info[action];
}

const char* KEYBINDS_modern_label(ModernAction action)
{
    switch (action) {
    case KB_MOD_FOOT_MOVE_FORWARD:
        return LOC_own("Move Forward");
    case KB_MOD_FOOT_MOVE_BACKWARD:
        return LOC_own("Move Backward");
    case KB_MOD_FOOT_MOVE_LEFT:
        return LOC_own("Move Left");
    case KB_MOD_FOOT_MOVE_RIGHT:
        return LOC_own("Move Right");
    case KB_MOD_FOOT_JUMP:
        return LOC_own("Jump");
    case KB_MOD_FOOT_SPRINT:
        return LOC_own("Sprint");
    case KB_MOD_FOOT_STEALTH:
        return LOC_own("Stealth / Crouch");
    case KB_MOD_FOOT_USE:
        return LOC_own("Use / Interact");
    case KB_MOD_FOOT_TACTICAL:
        return LOC_own("Slow Walk / Roll");
    case KB_MOD_FOOT_AIM:
        return LOC_own("Zoom / Back-step");
    case KB_MOD_FOOT_PUNCH:
        return LOC_own("Punch / Shoot");
    case KB_MOD_FOOT_KICK:
        return LOC_own("Kick");
    case KB_MOD_FOOT_WEAPON_NEXT:
        return LOC_own("Next Weapon");
    case KB_MOD_FOOT_WEAPON_PISTOL:
        return LOC_own("Pistol");
    case KB_MOD_FOOT_WEAPON_M16:
        return LOC_own("M16");
    case KB_MOD_FOOT_WEAPON_SHOTGUN:
        return LOC_own("Shotgun");
    case KB_MOD_FOOT_WEAPON_GRENADE:
        return LOC_own("Grenade");
    case KB_MOD_FOOT_WEAPON_MELEE:
        return LOC_own("Melee / Holster");
    case KB_MOD_CAR_ACCEL:
        return LOC_own("Accelerate");
    case KB_MOD_CAR_REVERSE:
        return LOC_own("Reverse");
    case KB_MOD_CAR_STEER_LEFT:
        return LOC_own("Steer Left");
    case KB_MOD_CAR_STEER_RIGHT:
        return LOC_own("Steer Right");
    case KB_MOD_CAR_BRAKE:
        return LOC_own("Brake / Handbrake");
    case KB_MOD_CAR_SIREN:
        return LOC_own("Siren");
    default:
        return "";
    }
}

const char* KEYBINDS_modern_hint(ModernAction action)
{
    switch (action) {
    case KB_MOD_FOOT_MOVE_FORWARD:
        return LOC_own("Run forward (camera-relative).");
    case KB_MOD_FOOT_MOVE_BACKWARD:
        return LOC_own("Run backward (camera-relative).");
    case KB_MOD_FOOT_MOVE_LEFT:
        return LOC_own("Run left (camera-relative).");
    case KB_MOD_FOOT_MOVE_RIGHT:
        return LOC_own("Run right (camera-relative).");
    case KB_MOD_FOOT_JUMP:
        return LOC_own("Jump, grab ledges, or backflip while backing away.");
    case KB_MOD_FOOT_SPRINT:
        return LOC_own("Hold while running to sprint.");
    case KB_MOD_FOOT_STEALTH:
        return LOC_own("Hold from standstill to crouch and crawl.");
    case KB_MOD_FOOT_USE:
        return LOC_own("Enter/exit car, pick up, arrest, search (hold), wall hug, switch fight target.");
    case KB_MOD_FOOT_TACTICAL:
        return LOC_own("Hold to walk quietly; tap while moving to roll (exits fighting stance).");
    case KB_MOD_FOOT_AIM:
        return LOC_own("Hold still to zoom; hold + back to walk backwards.");
    case KB_MOD_FOOT_PUNCH:
        return LOC_own("Punch, grapple, fire weapon, or pull pin & throw grenade.");
    case KB_MOD_FOOT_KICK:
        return LOC_own("Kick, sliding kick while running, flying kick in mid-air, or stomp.");
    case KB_MOD_FOOT_WEAPON_NEXT:
        return LOC_own("Switch to next carried weapon (Mouse Wheel also scrolls weapons).");
    case KB_MOD_FOOT_WEAPON_PISTOL:
        return LOC_own("Draw Pistol directly.");
    case KB_MOD_FOOT_WEAPON_M16:
        return LOC_own("Draw M16 rifle directly.");
    case KB_MOD_FOOT_WEAPON_SHOTGUN:
        return LOC_own("Draw Shotgun directly.");
    case KB_MOD_FOOT_WEAPON_GRENADE:
        return LOC_own("Equip Grenade directly.");
    case KB_MOD_FOOT_WEAPON_MELEE:
        return LOC_own("Holster gun or cycle fists, bat, and knife.");
    case KB_MOD_CAR_ACCEL:
        return LOC_own("Drive forward.");
    case KB_MOD_CAR_REVERSE:
        return LOC_own("Slow down and reverse.");
    case KB_MOD_CAR_STEER_LEFT:
        return LOC_own("Steer vehicle left.");
    case KB_MOD_CAR_STEER_RIGHT:
        return LOC_own("Steer vehicle right.");
    case KB_MOD_CAR_BRAKE:
        return LOC_own("Hard brake / handbrake slide turn.");
    case KB_MOD_CAR_SIREN:
        return LOC_own("Toggle emergency siren and beacon on police cars / ambulances.");
    default:
        return "";
    }
}

const char* KEYBINDS_classic_label(ClassicAction action)
{
    switch (action) {
    case KB_CLS_MOVE_FORWARD:
        return LOC_own("Move Forward");
    case KB_CLS_MOVE_BACKWARD:
        return LOC_own("Move Backward");
    case KB_CLS_TURN_LEFT:
        return LOC_own("Turn Left");
    case KB_CLS_TURN_RIGHT:
        return LOC_own("Turn Right");
    case KB_CLS_PUNCH:
        return LOC_own("Punch / Shoot / Gas");
    case KB_CLS_KICK:
        return LOC_own("Kick / Brake & Reverse");
    case KB_CLS_ACTION:
        return LOC_own("Action (Use / Sprint / Crouch)");
    case KB_CLS_JUMP:
        return LOC_own("Jump / Roll / Siren");
    case KB_CLS_INVENTORY:
        return LOC_own("Inventory / Next Weapon");
    case KB_CLS_FIRST_PERSON:
        return LOC_own("First-Person Look");
    case KB_CLS_CAM_BEHIND:
        return LOC_own("Camera Behind");
    case KB_CLS_CAM_LEFT:
        return LOC_own("Camera Left");
    case KB_CLS_CAM_RIGHT:
        return LOC_own("Camera Right");
    case KB_CLS_CAM_VIEW_1:
        return LOC_own("Camera View 1");
    case KB_CLS_CAM_VIEW_2:
        return LOC_own("Camera View 2");
    case KB_CLS_CAM_VIEW_3:
        return LOC_own("Camera View 3");
    default:
        return "";
    }
}

const char* KEYBINDS_classic_hint(ClassicAction action)
{
    switch (action) {
    case KB_CLS_MOVE_FORWARD:
        return LOC_own("Run forward; accelerate in vehicle; look up in 1st-person.");
    case KB_CLS_MOVE_BACKWARD:
        return LOC_own("Walk backward; brake & reverse in vehicle; duck in fight; look down.");
    case KB_CLS_TURN_LEFT:
        return LOC_own("Turn Darci left; steer left in vehicle; turn left in 1st-person.");
    case KB_CLS_TURN_RIGHT:
        return LOC_own("Turn Darci right; steer right in vehicle; turn right in 1st-person.");
    case KB_CLS_PUNCH:
        return LOC_own("Punch, grapple, shoot, throw; also accelerates in a vehicle.");
    case KB_CLS_KICK:
        return LOC_own("Kick, slide, flying kick, stomp; also brakes and reverses in a vehicle.");
    case KB_CLS_ACTION:
        return LOC_own("Interact / enter-exit car / arrest; hold running to sprint; hold still to crouch.");
    case KB_CLS_JUMP:
        return LOC_own("Jump, side roll (Left/Right+Jump), backflip (Down+Jump); siren in vehicle.");
    case KB_CLS_INVENTORY:
        return LOC_own("Draw best weapon when unarmed; cycle carried weapons and fists.");
    case KB_CLS_FIRST_PERSON:
        return LOC_own("Hold to look around in 1st-person with direction keys (Punch fires).");
    case KB_CLS_CAM_BEHIND:
        return LOC_own("Snap camera behind Darci.");
    case KB_CLS_CAM_LEFT:
        return LOC_own("Rotate camera left.");
    case KB_CLS_CAM_RIGHT:
        return LOC_own("Rotate camera right.");
    case KB_CLS_CAM_VIEW_1:
        return LOC_own("Close / low camera preset.");
    case KB_CLS_CAM_VIEW_2:
        return LOC_own("Medium camera preset.");
    case KB_CLS_CAM_VIEW_3:
        return LOC_own("High / wide camera preset.");
    default:
        return "";
    }
}

const char* KEYBINDS_section_label(KeybindSection section)
{
    switch (section) {
    case KEYBIND_SEC_MODERN_FOOT:
        return LOC_own("ON FOOT");
    case KEYBIND_SEC_MODERN_CAR:
        return LOC_own("IN VEHICLE");
    case KEYBIND_SEC_CLASSIC_CORE:
        return LOC_own("CLASSIC CONTROLS (1999)");
    case KEYBIND_SEC_CLASSIC_CAMERA:
        return LOC_own("CAMERA");
    default:
        return "";
    }
}
