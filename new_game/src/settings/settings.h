#pragma once

// Unified Settings Menu & Configurable FOV / QoL (OpenChaos addition, gated
// behind g_feature_flags.ext_settings_menu).
//
// Thin public hook & runtime-accessor API included by engine files.
// When g_feature_flags.ext_settings_menu is false, accessors return exact
// upstream/pre-feature defaults and UI hooks behave as no-ops.

#include "engine/core/types.h"

// Pause-menu word[] sentinel (250 is used by ACHIEVEMENTS_PAUSE_WORD_SENTINEL).
static constexpr UBYTE SETTINGS_PAUSE_WORD_SENTINEL = 251;

// Runtime video accessors (return upstream defaults when ext_settings_menu is false).
float SETTINGS_get_fov_scale(void); // [0.75f .. 1.40f], default 1.0f
bool SETTINGS_get_ultrawide_unlock(void); // false = clamp at FOV_CAP_ASPECT (18:9)
bool SETTINGS_get_exclusive_fullscreen(void); // false when ext_settings_menu is false
bool SETTINGS_get_borderless_live(void); // Windows-only; false when ext_settings_menu is false or non-Windows

// Frontend hooks (ui/frontend/frontend.cpp).
bool SETTINGS_frontend_intercept_config(SBYTE* out_mode); // redirects FE_CONFIG -> FE_SETTINGS when enabled
void SETTINGS_frontend_on_mode(SBYTE mode, bool bDoTransition);
void SETTINGS_frontend_display_overlay(void);
bool SETTINGS_frontend_handle_input(SLONG input, UBYTE any_button, UBYTE* out_res);

// Pause menu hooks (ui/menus/gamemenu.cpp).
void SETTINGS_pause_menu_hook(UBYTE* row);
void SETTINGS_pause_open(void);
bool SETTINGS_pause_handle_cancel(void); // returns true if sub-state consumed Cancel; false = close to PAUSE
bool SETTINGS_pause_process(void); // returns true while staying in Settings; false = return to PAUSE
void SETTINGS_pause_draw(void);

// True while Key Bindings is actively capturing a key or mouse button.
// Gates gamemenu.cpp pause-cancel/start interception so Esc and other inputs
// are handled exclusively by capture mode with zero leak.
bool SETTINGS_is_capturing_input(void);
