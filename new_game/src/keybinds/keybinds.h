#pragma once

// Unified Keyboard & Mouse (KBM) Keybinding Module.
//
// Owns both Modern (24 rebindable actions: 18 On-Foot + 6 decoupled In-Vehicle)
// and Classic 1999 PC (16 keyboard-only actions: 10 Core + 6 Camera) control
// schemes, JSON persistence in OpenChaos.config.json (controls.scheme,
// keybinds_modern, keybinds_classic), context-scoped conflict swapping, compact
// FONT2D-safe display names, and unified input_frame runtime queries.

// ---------------------------------------------------------------------------
// Core types
// ---------------------------------------------------------------------------

enum ControlScheme {
    CONTROL_SCHEME_MODERN = 0,
    CONTROL_SCHEME_CLASSIC = 1,
};

enum KbmBindKind {
    KBM_BIND_NONE = 0,
    KBM_BIND_KEY = 1, // code = KKEY_* (1..255)
    KBM_BIND_MBTN = 2, // code = MBTN_* (0..INPUT_MBTN_COUNT-1)
};

struct KbmBind {
    KbmBindKind kind;
    int code;
};

inline bool operator==(const KbmBind& a, const KbmBind& b)
{
    if (a.kind != b.kind)
        return false;
    if (a.kind == KBM_BIND_NONE)
        return true;
    return a.code == b.code;
}

inline bool operator!=(const KbmBind& a, const KbmBind& b)
{
    return !(a == b);
}

inline KbmBind KBM_none() { return { KBM_BIND_NONE, 0 }; }
inline KbmBind KBM_key(int kkey) { return { KBM_BIND_KEY, kkey }; }
inline KbmBind KBM_mbtn(int mbtn) { return { KBM_BIND_MBTN, mbtn }; }

// ---------------------------------------------------------------------------
// Action catalogs & UI metadata
// ---------------------------------------------------------------------------

enum ModernAction {
    // On-Foot (18) — conflict context KEYBIND_CTX_MODERN_FOOT
    KB_MOD_FOOT_MOVE_FORWARD = 0,
    KB_MOD_FOOT_MOVE_BACKWARD,
    KB_MOD_FOOT_MOVE_LEFT,
    KB_MOD_FOOT_MOVE_RIGHT,
    KB_MOD_FOOT_JUMP,
    KB_MOD_FOOT_SPRINT,
    KB_MOD_FOOT_STEALTH,
    KB_MOD_FOOT_USE,
    KB_MOD_FOOT_TACTICAL,
    KB_MOD_FOOT_AIM,
    KB_MOD_FOOT_PUNCH,
    KB_MOD_FOOT_KICK,
    KB_MOD_FOOT_WEAPON_NEXT,
    KB_MOD_FOOT_WEAPON_PISTOL,
    KB_MOD_FOOT_WEAPON_M16,
    KB_MOD_FOOT_WEAPON_SHOTGUN,
    KB_MOD_FOOT_WEAPON_GRENADE,
    KB_MOD_FOOT_WEAPON_MELEE,

    // In-Vehicle (6) — conflict context KEYBIND_CTX_MODERN_CAR (independent from On-Foot)
    KB_MOD_CAR_ACCEL,
    KB_MOD_CAR_REVERSE,
    KB_MOD_CAR_STEER_LEFT,
    KB_MOD_CAR_STEER_RIGHT,
    KB_MOD_CAR_BRAKE,
    KB_MOD_CAR_SIREN,

    KB_MOD_COUNT
};

enum ClassicAction {
    // Classic Controls 1999 (10) — conflict context KEYBIND_CTX_CLASSIC
    KB_CLS_MOVE_FORWARD = 0,
    KB_CLS_MOVE_BACKWARD,
    KB_CLS_TURN_LEFT,
    KB_CLS_TURN_RIGHT,
    KB_CLS_PUNCH,
    KB_CLS_KICK,
    KB_CLS_ACTION,
    KB_CLS_JUMP,
    KB_CLS_INVENTORY,
    KB_CLS_FIRST_PERSON,

    // Camera (6) — shares conflict context KEYBIND_CTX_CLASSIC
    KB_CLS_CAM_BEHIND,
    KB_CLS_CAM_LEFT,
    KB_CLS_CAM_RIGHT,
    KB_CLS_CAM_VIEW_1,
    KB_CLS_CAM_VIEW_2,
    KB_CLS_CAM_VIEW_3,

    KB_CLS_COUNT
};

enum KeybindContext {
    KEYBIND_CTX_MODERN_FOOT = 0,
    KEYBIND_CTX_MODERN_CAR = 1,
    KEYBIND_CTX_CLASSIC = 2,
};

enum KeybindSection {
    KEYBIND_SEC_MODERN_FOOT = 0,
    KEYBIND_SEC_MODERN_CAR = 1,
    KEYBIND_SEC_CLASSIC_CORE = 2,
    KEYBIND_SEC_CLASSIC_CAMERA = 3,
    KEYBIND_SEC_COUNT
};

struct KeybindActionInfo {
    const char* config_key;
    KeybindContext context;
    KeybindSection section;
    const char* glyph_xbox_primary; // input_prompt_map id (e.g. "xb_a"), or nullptr
    const char* glyph_xbox_secondary; // second glyph for 2-icon chords (Grenade), or nullptr
    const char* glyph_ps_primary; // input_prompt_map id (e.g. "ps_cross"), or nullptr
    const char* glyph_ps_secondary; // second glyph for 2-icon chords (Grenade), or nullptr
};

// ---------------------------------------------------------------------------
// Lifecycle & scheme control
// ---------------------------------------------------------------------------

// Load active control scheme and both Modern/Classic binding tables from
// OpenChaos.config.json (falling back safely to defaults on invalid tokens).
// Safe to call after OC_CONFIG_load(); getters also lazy-init if needed.
void KEYBINDS_init(void);

ControlScheme KEYBINDS_get_scheme(void);
void KEYBINDS_set_scheme(ControlScheme scheme);

// True when Classic control scheme is selected AND Keyboard+Mouse is the
// currently active input device (touching a gamepad hot-switches back to
// Modern analog gamepad controls).
bool KEYBINDS_is_classic_kbm_active(void);

// ---------------------------------------------------------------------------
// Binding access, context-scoped swap & reset
// ---------------------------------------------------------------------------

KbmBind KEYBINDS_get_modern(ModernAction action);
KbmBind KEYBINDS_get_modern_default(ModernAction action);
// Assigns `bind` to `action`, swapping with any conflicting action in the same
// conflict context (On-Foot vs On-Foot; In-Vehicle vs In-Vehicle). Persists
// immediately to OpenChaos.config.json. Returns false if `bind` is reserved or
// invalid. When non-null, *out_swapped receives the swapped action (or
// KB_MOD_COUNT if no conflict occurred).
bool KEYBINDS_set_modern(ModernAction action, KbmBind bind, ModernAction* out_swapped = nullptr);

KbmBind KEYBINDS_get_classic(ClassicAction action);
KbmBind KEYBINDS_get_classic_default(ClassicAction action);
// Assigns keyboard-only `bind` to `action`, swapping within KEYBIND_CTX_CLASSIC.
// Rejects mouse buttons, reserved keys, and invalid codes. Persists immediately.
// When non-null, *out_swapped receives the swapped action (or KB_CLS_COUNT).
bool KEYBINDS_set_classic(ClassicAction action, KbmBind bind, ClassicAction* out_swapped = nullptr);

// Reset bindings to defaults and persist immediately.
void KEYBINDS_reset_modern(void);
void KEYBINDS_reset_classic(void);
void KEYBINDS_reset_active_scheme(void);

// ---------------------------------------------------------------------------
// Unified runtime input queries (wrap input_frame keyboard & mouse APIs)
// ---------------------------------------------------------------------------

bool KEYBINDS_bind_held(KbmBind bind);
bool KEYBINDS_bind_just_pressed(KbmBind bind);
bool KEYBINDS_bind_press_pending(KbmBind bind);
void KEYBINDS_bind_consume(KbmBind bind);
void KEYBINDS_bind_force_release(KbmBind bind);

bool KEYBINDS_modern_held(ModernAction action);
bool KEYBINDS_modern_just_pressed(ModernAction action);
bool KEYBINDS_modern_press_pending(ModernAction action);
void KEYBINDS_modern_consume(ModernAction action);

bool KEYBINDS_classic_held(ClassicAction action);
bool KEYBINDS_classic_just_pressed(ClassicAction action);
bool KEYBINDS_classic_press_pending(ClassicAction action);
void KEYBINDS_classic_consume(ClassicAction action);

// Force-release all currently bound gameplay keys/mouse buttons across both
// schemes (called on level load and scheme switch).
void KEYBINDS_release_all_gameplay(void);

// ---------------------------------------------------------------------------
// Validation, token serialization & FONT2D-safe display names
// ---------------------------------------------------------------------------

// True for permanently reserved or out-of-range scancodes (KKEY_ESCAPE,
// KKEY_F1, <= 0, >= 256).
bool KEYBINDS_is_reserved_key(int kkey);

// Compact FONT2D-safe display label (e.g. "W", "L-Shift", "Space", "LMB",
// "RMB", "MMB", "Mouse 4", "Mouse 5", "Del", "PgDn", "<>", "Tilde", "---").
const char* KEYBINDS_format_bind(KbmBind bind);

// Readable config token (e.g. "KKEY_W", "KKEY_LSHIFT", "MBTN_LEFT", "MBTN_X1",
// "NONE"). Used for JSON persistence in OpenChaos.config.json.
const char* KEYBINDS_bind_to_token(KbmBind bind);
bool KEYBINDS_bind_from_token(const char* token, KbmBind* out_bind);

// ---------------------------------------------------------------------------
// Metadata & localized UI strings (static literals routed through LOC_own())
// ---------------------------------------------------------------------------

const KeybindActionInfo& KEYBINDS_modern_info(ModernAction action);
const KeybindActionInfo& KEYBINDS_classic_info(ClassicAction action);

const char* KEYBINDS_modern_label(ModernAction action);
const char* KEYBINDS_modern_hint(ModernAction action);
const char* KEYBINDS_classic_label(ClassicAction action);
const char* KEYBINDS_classic_hint(ClassicAction action);
const char* KEYBINDS_section_label(KeybindSection section);
