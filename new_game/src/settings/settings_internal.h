#pragma once

// Internal interface shared between settings_core.cpp and settings_ui.cpp.
// Not included by upstream engine files (which only include settings.h).

#include "engine/platform/sdl3_bridge.h"

#include <vector>

// ---- Named limits, defaults, and step sizes --------------------------------

static constexpr float SETTINGS_FOV_MIN = 0.75f;
static constexpr float SETTINGS_FOV_MAX = 1.40f;
static constexpr float SETTINGS_FOV_DEFAULT = 1.00f;
static constexpr float SETTINGS_FOV_STEP = 0.05f;

static constexpr float SETTINGS_RENDER_SCALE_MIN = 0.25f;
static constexpr float SETTINGS_RENDER_SCALE_MAX = 1.00f;
static constexpr float SETTINGS_RENDER_SCALE_DEFAULT = 1.00f;
static constexpr float SETTINGS_RENDER_SCALE_STEP = 0.05f;

static constexpr int SETTINGS_MIN_WINDOW_W = 640;
static constexpr int SETTINGS_MIN_WINDOW_H = 480;

static constexpr float SETTINGS_SENS_MIN = 0.00f;
static constexpr float SETTINGS_SENS_MAX = 1.00f;
static constexpr float SETTINGS_SENS_DEFAULT = 0.40f;
static constexpr float SETTINGS_SENS_STEP = 0.05f;

static constexpr float SETTINGS_GAMEPLAY_DZ_MIN = 0.00f;
static constexpr float SETTINGS_GAMEPLAY_DZ_MAX = 0.50f;
static constexpr float SETTINGS_GAMEPLAY_DZ_DEFAULT = 0.25f;
static constexpr float SETTINGS_GAMEPLAY_DZ_STEP = 0.05f;

static constexpr float SETTINGS_MENU_DZ_MIN = 0.10f;
static constexpr float SETTINGS_MENU_DZ_MAX = 0.50f;
static constexpr float SETTINGS_MENU_DZ_DEFAULT = 0.25f;
static constexpr float SETTINGS_MENU_DZ_STEP = 0.05f;

static constexpr float SETTINGS_VOL_MIN = 0.00f;
static constexpr float SETTINGS_VOL_MAX = 1.00f;
static constexpr float SETTINGS_VOL_DEFAULT = 1.00f;
static constexpr float SETTINGS_VOL_STEP = 0.05f;

// ---- Helpers ---------------------------------------------------------------

// Step a float setting cleanly onto the step grid (dir < 0 = down, dir > 0 = up),
// clamping to [lo, hi] and rounding away binary floating-point drift.
float SETTINGS_step_float(float current, int dir, float step, float lo, float hi);

// ---- Video (live) ----------------------------------------------------------

void SETTINGS_set_fov_scale(float scale);
void SETTINGS_set_ultrawide_unlock(bool enabled);

float SETTINGS_get_render_scale(void);
void SETTINGS_set_render_scale(float scale);

int SETTINGS_get_fps_cap(void);
void SETTINGS_set_fps_cap(int cap);
// Step through FPS presets (30..300, 0 = Unlimited); preserves custom values until stepped.
int SETTINGS_step_fps_cap(int current_cap, int dir);

bool SETTINGS_get_vsync(void);
void SETTINGS_set_vsync(bool enabled);

bool SETTINGS_get_antialiasing(void);
void SETTINGS_set_antialiasing(bool enabled);

bool SETTINGS_get_crt_effect(void);
void SETTINGS_set_crt_effect(bool enabled);

// ---- Video (restart-staged: display mode & resolutions) --------------------

enum class SettingsDisplayMode : int {
    Borderless = 0,     // video.fullscreen = true,  exclusive_fullscreen = false, borderless_live = false
    BorderlessLive = 1, // video.fullscreen = true,  exclusive_fullscreen = false, borderless_live = true (_WIN32 only)
    Fullscreen = 2,     // video.fullscreen = true,  exclusive_fullscreen = true,  borderless_live = false
    Windowed = 3,       // video.fullscreen = false, exclusive_fullscreen = false, borderless_live = false
    Count = 4
};

SettingsDisplayMode SETTINGS_get_display_mode(void);
void SETTINGS_get_fullscreen_resolution(int* out_w, int* out_h);
void SETTINGS_get_windowed_resolution(int* out_w, int* out_h);

// Build sorted, deduplicated list of raw hardware Exclusive Fullscreen
// resolutions from SDL_GetFullscreenDisplayModes() (>= 640x480), preserving
// (current_w, current_h) if > 0. Also outputs physical desktop size when non-null.
std::vector<SDL3_DisplaySize> SETTINGS_build_fullscreen_resolution_list(
    int current_w, int current_h, int* out_desktop_w, int* out_desktop_h);

// Build sorted, deduplicated list of windowed resolutions: physical modes from
// SDL3 filtered to >= 640x480 and <= desktop, merged with standard presets <=
// desktop, plus (current_w, current_h) if not already present.
std::vector<SDL3_DisplaySize> SETTINGS_build_windowed_resolution_list(
    int current_w, int current_h);

// Persist staged display mode / independent fullscreen & windowed resolution
// changes. Automatically clears video.windowed_maximized = false whenever the
// windowed resolution changes or display mode switches to Windowed so
// SetupHost() honors the selected size on restart.
void SETTINGS_save_display_restart_settings(
    SettingsDisplayMode mode, bool mode_changed,
    int fs_w, int fs_h, bool fs_res_changed,
    int win_w, int win_h, bool win_res_changed);

// Persist staged localization.mod value and trigger clean restart.
void SETTINGS_save_language_setting(const char* mod_folder);
void SETTINGS_request_restart(void);

// ---- Graphics detail flags (live) ------------------------------------------

struct SettingsDetails {
    bool shadows;
    bool moon_reflection;
    bool people_reflection;
    bool puddles;
    bool rain;
    bool mist;
    bool stars;
    bool skyline;
    bool dirt;
    bool crinkles;
    bool filter; // true = Bilinear, false = Nearest
};

SettingsDetails SETTINGS_get_details(void);
void SETTINGS_set_details(const SettingsDetails& details);

// ---- Controls (live) -------------------------------------------------------

float SETTINGS_get_mouse_sensitivity(void);
void SETTINGS_set_mouse_sensitivity(float sens);

bool SETTINGS_get_mouse_invert_y(void);
void SETTINGS_set_mouse_invert_y(bool invert);

float SETTINGS_get_gamepad_sensitivity(void);
void SETTINGS_set_gamepad_sensitivity(float sens);

bool SETTINGS_get_gamepad_invert_y(void);
void SETTINGS_set_gamepad_invert_y(bool invert);

float SETTINGS_get_gameplay_deadzone(void);
void SETTINGS_set_gameplay_deadzone(float frac);

float SETTINGS_get_menu_deadzone(void);
void SETTINGS_set_menu_deadzone(float frac);

// ---- Audio (live) ----------------------------------------------------------

void SETTINGS_get_audio_volumes(float* out_fx, float* out_amb, float* out_mus);
void SETTINGS_set_audio_volumes(float fx, float amb, float mus);

// ---- Game (live) -----------------------------------------------------------

bool SETTINGS_get_scanner_follows(void);
void SETTINGS_set_scanner_follows(bool follows_character);

bool SETTINGS_get_play_movie(void);
void SETTINGS_set_play_movie(bool play);
