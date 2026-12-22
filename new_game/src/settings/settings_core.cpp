// Unified Settings Menu — core runtime accessors, live setters, and resolution
// list builder. Kept strictly self-contained under src/settings/ per the
// minimal-invasion policy (see docs/settings_menu_spec.md).

#include "settings/settings.h"
#include "settings/settings_internal.h"

#include "camera/look_sensitivity.h"
#include "config.h"
#include "engine/audio/mfx.h"
#include "engine/graphics/graphics_engine/backend_opengl/postprocess/composition.h"
#include "engine/graphics/graphics_engine/backend_opengl/postprocess/crt_effect.h"
#include "engine/graphics/graphics_engine/game_graphics_engine.h"
#include "engine/graphics/pipeline/aeng.h"
#include "engine/input/input_frame.h"
#include "engine/io/oc_config.h"
#include "engine/platform/host.h"
#include "engine/platform/sdl3_bridge.h"
#include "feature_flags.h"
#include "game/game_globals.h"
#include "ui/hud/panel_globals.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstddef>

namespace {

// Upper bound for SDL3 display-mode enumeration buffer.
constexpr int MAX_SDL_DISPLAY_MODES = 128;

// Small epsilon for grid-snapping float steps without landing on the same tick.
constexpr float FLOAT_STEP_EPSILON = 1e-4f;

// Rounding scale to keep 0.05-stepped values tidy in JSON (hundredths).
constexpr float FLOAT_ROUND_SCALE = 100.0f;

// Standard FPS limit presets (0 = Unlimited, placed last as the highest option).
constexpr int k_fps_presets[] = { 30, 60, 75, 90, 120, 144, 165, 240, 300, 0 };
constexpr int k_fps_preset_count = (int)(sizeof(k_fps_presets) / sizeof(k_fps_presets[0]));

// Common windowed resolutions merged with SDL3 modes (all filtered <= desktop).
constexpr SDL3_DisplaySize k_standard_resolutions[] = {
    { 640, 480 },
    { 800, 600 },
    { 1024, 768 },
    { 1280, 720 },
    { 1280, 800 },
    { 1366, 768 },
    { 1440, 900 },
    { 1600, 900 },
    { 1600, 1050 },
    { 1920, 1080 },
    { 1920, 1200 },
    { 2560, 1080 },
    { 2560, 1440 },
    { 3440, 1440 },
    { 3840, 2160 },
};

// Lazily cached runtime video settings read on hot render paths.
bool s_video_cache_loaded = false;
float s_fov_scale = SETTINGS_FOV_DEFAULT;
bool s_ultrawide_unlock = false;

float clamp_float(float v, float lo, float hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

void ensure_video_cache_loaded()
{
    if (s_video_cache_loaded)
        return;
    s_video_cache_loaded = true;
    s_fov_scale = OC_CONFIG_get_float("video", "fov_scale",
        SETTINGS_FOV_DEFAULT, SETTINGS_FOV_MIN, SETTINGS_FOV_MAX);
    s_ultrawide_unlock = OC_CONFIG_get_int("video", "ultrawide_unlock", 0) != 0;
}

int normalize_fps_cap(int cap)
{
    if (cap <= 0)
        return 0;
    if (cap < RENDER_FPS_MIN_CAP)
        return (int)RENDER_FPS_MIN_CAP;
    return cap;
}

} // namespace

// ---- Public runtime video accessors (settings.h) ---------------------------

float SETTINGS_get_fov_scale(void)
{
    if (!g_feature_flags.ext_settings_menu)
        return OC_FOV_MULTIPLIER;
    ensure_video_cache_loaded();
    return s_fov_scale;
}

bool SETTINGS_get_ultrawide_unlock(void)
{
    if (!g_feature_flags.ext_settings_menu)
        return false;
    ensure_video_cache_loaded();
    return s_ultrawide_unlock;
}

bool SETTINGS_get_exclusive_fullscreen(void)
{
    if (!g_feature_flags.ext_settings_menu)
        return false;
    return OC_CONFIG_get_int("video", "exclusive_fullscreen", 0) != 0;
}

bool SETTINGS_get_borderless_live(void)
{
#ifdef _WIN32
    if (!g_feature_flags.ext_settings_menu)
        return false;
    return OC_CONFIG_get_int("video", "borderless_live", 0) != 0;
#else
    return false;
#endif
}

// ---- Helpers ---------------------------------------------------------------

float SETTINGS_step_float(float current, int dir, float step, float lo, float hi)
{
    if (dir == 0 || step <= 0.0f)
        return clamp_float(current, lo, hi);

    const float ratio = current / step;
    float next_idx = 0.0f;
    if (dir > 0)
        next_idx = std::floor(ratio + FLOAT_STEP_EPSILON) + 1.0f;
    else
        next_idx = std::ceil(ratio - FLOAT_STEP_EPSILON) - 1.0f;

    float next_val = next_idx * step;
    next_val = std::round(next_val * FLOAT_ROUND_SCALE) / FLOAT_ROUND_SCALE;
    return clamp_float(next_val, lo, hi);
}

// ---- Video (live) ----------------------------------------------------------

void SETTINGS_set_fov_scale(float scale)
{
    ensure_video_cache_loaded();
    scale = clamp_float(scale, SETTINGS_FOV_MIN, SETTINGS_FOV_MAX);
    s_fov_scale = scale;
    OC_CONFIG_set_float("video", "fov_scale", scale);
}

void SETTINGS_set_ultrawide_unlock(bool enabled)
{
    ensure_video_cache_loaded();
    s_ultrawide_unlock = enabled;
    OC_CONFIG_set_bool("video", "ultrawide_unlock", enabled);
    ge_resize_display();
}

float SETTINGS_get_render_scale(void)
{
    return OC_CONFIG_get_float("video", "render_scale",
        SETTINGS_RENDER_SCALE_DEFAULT, SETTINGS_RENDER_SCALE_MIN, SETTINGS_RENDER_SCALE_MAX);
}

void SETTINGS_set_render_scale(float scale)
{
    scale = clamp_float(scale, SETTINGS_RENDER_SCALE_MIN, SETTINGS_RENDER_SCALE_MAX);
    OC_CONFIG_set_float("video", "render_scale", scale);
    ge_resize_display();
}

int SETTINGS_get_fps_cap(void)
{
    const int raw = OC_CONFIG_get_int("video", "fps_cap", (int)RENDER_FPS_DEFAULT_CAP);
    return normalize_fps_cap(raw);
}

void SETTINGS_set_fps_cap(int cap)
{
    const int normalized = normalize_fps_cap(cap);
    g_render_fps_cap = (SLONG)normalized;
    OC_CONFIG_set_int("video", "fps_cap", normalized);
}

int SETTINGS_step_fps_cap(int current_cap, int dir)
{
    const int cur = normalize_fps_cap(current_cap);
    // Positive presets occupy indices [0 .. k_fps_preset_count - 2]; last entry is 0 (Unlimited).
    const int pos_count = k_fps_preset_count - 1;

    if (dir > 0) {
        if (cur == 0)
            return 0; // already Unlimited
        for (int i = 0; i < pos_count; i++) {
            if (k_fps_presets[i] > cur)
                return k_fps_presets[i];
        }
        return 0; // beyond highest finite preset -> Unlimited
    }

    if (dir < 0) {
        if (cur == 0)
            return k_fps_presets[pos_count - 1]; // Unlimited -> highest finite preset (300)
        for (int i = pos_count - 1; i >= 0; i--) {
            if (k_fps_presets[i] < cur)
                return k_fps_presets[i];
        }
        return k_fps_presets[0]; // floor at lowest preset (30)
    }

    return cur;
}

bool SETTINGS_get_vsync(void)
{
    return OC_CONFIG_get_int("video", "vsync", 1) != 0;
}

void SETTINGS_set_vsync(bool enabled)
{
    OC_CONFIG_set_bool("video", "vsync", enabled);
    sdl3_gl_configure_vsync(enabled);
}

bool SETTINGS_get_antialiasing(void)
{
    return composition_get_aa();
}

void SETTINGS_set_antialiasing(bool enabled)
{
    OC_CONFIG_set_bool("video", "antialiasing", enabled);
    composition_set_aa(enabled);
}

bool SETTINGS_get_crt_effect(void)
{
    return g_crt_enabled;
}

void SETTINGS_set_crt_effect(bool enabled)
{
    g_crt_enabled = enabled;
    OC_CONFIG_set_bool("video", "crt_effect", enabled);
}

// ---- Video (restart-staged: display mode & resolutions) --------------------

SettingsDisplayMode SETTINGS_get_display_mode(void)
{
    const bool fullscreen = OC_CONFIG_get_int("video", "fullscreen", 1) != 0;
    if (!fullscreen)
        return SettingsDisplayMode::Windowed;
    if (SETTINGS_get_exclusive_fullscreen())
        return SettingsDisplayMode::Fullscreen;
#ifdef _WIN32
    if (SETTINGS_get_borderless_live())
        return SettingsDisplayMode::BorderlessLive;
#endif
    return SettingsDisplayMode::Borderless;
}

void SETTINGS_get_fullscreen_resolution(int* out_w, int* out_h)
{
    if (out_w)
        *out_w = OC_CONFIG_get_int("video", "fullscreen_width", 0, 0, INT_MAX);
    if (out_h)
        *out_h = OC_CONFIG_get_int("video", "fullscreen_height", 0, 0, INT_MAX);
}

void SETTINGS_get_windowed_resolution(int* out_w, int* out_h)
{
    if (out_w)
        *out_w = OC_CONFIG_get_int("video", "windowed_width", SETTINGS_MIN_WINDOW_W, 1, INT_MAX);
    if (out_h)
        *out_h = OC_CONFIG_get_int("video", "windowed_height", SETTINGS_MIN_WINDOW_H, 1, INT_MAX);
}

std::vector<SDL3_DisplaySize> SETTINGS_build_fullscreen_resolution_list(
    int current_w, int current_h, int* out_desktop_w, int* out_desktop_h)
{
    SDL3_DisplaySize sdl_modes[MAX_SDL_DISPLAY_MODES];
    int desk_w = 0;
    int desk_h = 0;
    const int sdl_count = sdl3_display_get_fullscreen_resolutions(
        sdl_modes, MAX_SDL_DISPLAY_MODES, &desk_w, &desk_h);

    if (out_desktop_w)
        *out_desktop_w = desk_w;
    if (out_desktop_h)
        *out_desktop_h = desk_h;

    std::vector<SDL3_DisplaySize> list;
    list.reserve((size_t)sdl_count + 1u);

    for (int i = 0; i < sdl_count; i++) {
        if (sdl_modes[i].width >= SETTINGS_MIN_WINDOW_W
            && sdl_modes[i].height >= SETTINGS_MIN_WINDOW_H) {
            list.push_back(sdl_modes[i]);
        }
    }

    // Preserve an existing explicit fullscreen selection (e.g. hand-edited or
    // from another display) until the user steps it.
    if (current_w > 0 && current_h > 0)
        list.push_back({ current_w, current_h });

    if (list.empty()) {
        if (desk_w >= SETTINGS_MIN_WINDOW_W && desk_h >= SETTINGS_MIN_WINDOW_H)
            list.push_back({ desk_w, desk_h });
        else
            list.push_back({ SETTINGS_MIN_WINDOW_W, SETTINGS_MIN_WINDOW_H });
    }

    std::sort(list.begin(), list.end(), [](const SDL3_DisplaySize& a, const SDL3_DisplaySize& b) {
        if (a.width != b.width)
            return a.width < b.width;
        return a.height < b.height;
    });
    list.erase(std::unique(list.begin(), list.end(), [](const SDL3_DisplaySize& a, const SDL3_DisplaySize& b) {
        return a.width == b.width && a.height == b.height;
    }),
        list.end());

    return list;
}

std::vector<SDL3_DisplaySize> SETTINGS_build_windowed_resolution_list(int current_w, int current_h)
{
    SDL3_DisplaySize sdl_modes[MAX_SDL_DISPLAY_MODES];
    int desk_w = 0;
    int desk_h = 0;
    const int sdl_count = sdl3_display_get_resolutions(sdl_modes, MAX_SDL_DISPLAY_MODES, &desk_w, &desk_h);

    auto fits_bounds = [&](int w, int h) -> bool {
        if (w < SETTINGS_MIN_WINDOW_W || h < SETTINGS_MIN_WINDOW_H)
            return false;
        if (desk_w > 0 && desk_h > 0 && (w > desk_w || h > desk_h))
            return false;
        return true;
    };

    std::vector<SDL3_DisplaySize> list;
    list.reserve((size_t)sdl_count + (sizeof(k_standard_resolutions) / sizeof(k_standard_resolutions[0])) + 1u);

    for (int i = 0; i < sdl_count; i++) {
        if (fits_bounds(sdl_modes[i].width, sdl_modes[i].height))
            list.push_back(sdl_modes[i]);
    }

    for (const auto& preset : k_standard_resolutions) {
        if (fits_bounds(preset.width, preset.height))
            list.push_back(preset);
    }

    // Always include the currently configured resolution so hand-edited sizes
    // remain visible and accurately represented until the user changes them.
    if (current_w > 0 && current_h > 0)
        list.push_back({ current_w, current_h });

    if (list.empty())
        list.push_back({ SETTINGS_MIN_WINDOW_W, SETTINGS_MIN_WINDOW_H });

    std::sort(list.begin(), list.end(), [](const SDL3_DisplaySize& a, const SDL3_DisplaySize& b) {
        if (a.width != b.width)
            return a.width < b.width;
        return a.height < b.height;
    });
    list.erase(std::unique(list.begin(), list.end(), [](const SDL3_DisplaySize& a, const SDL3_DisplaySize& b) {
        return a.width == b.width && a.height == b.height;
    }),
        list.end());

    return list;
}

void SETTINGS_save_display_restart_settings(
    SettingsDisplayMode mode, bool mode_changed,
    int fs_w, int fs_h, bool fs_res_changed,
    int win_w, int win_h, bool win_res_changed)
{
    if (mode_changed) {
        const bool fullscreen = (mode != SettingsDisplayMode::Windowed);
        const bool exclusive = (mode == SettingsDisplayMode::Fullscreen);
#ifdef _WIN32
        const bool borderless_live = (mode == SettingsDisplayMode::BorderlessLive);
#else
        const bool borderless_live = false;
#endif
        OC_CONFIG_set_bool("video", "fullscreen", fullscreen);
        OC_CONFIG_set_bool("video", "exclusive_fullscreen", exclusive);
        OC_CONFIG_set_bool("video", "borderless_live", borderless_live);
    }

    if (fs_res_changed && fs_w > 0 && fs_h > 0) {
        OC_CONFIG_set_int("video", "fullscreen_width", fs_w);
        OC_CONFIG_set_int("video", "fullscreen_height", fs_h);
    }

    if (win_res_changed && win_w > 0 && win_h > 0) {
        OC_CONFIG_set_int("video", "windowed_width", win_w);
        OC_CONFIG_set_int("video", "windowed_height", win_h);
    }

    // Clear windowed_maximized whenever saving a windowed resolution or
    // switching into Windowed mode so SetupHost() honors the selected size.
    if (win_res_changed || (mode_changed && mode == SettingsDisplayMode::Windowed))
        OC_CONFIG_set_bool("video", "windowed_maximized", false);
}

void SETTINGS_save_language_setting(const char* mod_folder)
{
    OC_CONFIG_set_string("localization", "mod", mod_folder ? mod_folder : "");
}

void SETTINGS_request_restart(void)
{
    HOST_request_restart();
}

// ---- Graphics detail flags (live) ------------------------------------------

SettingsDetails SETTINGS_get_details(void)
{
    int stars = 1, shadows = 1, moon_refl = 1, people_refl = 1;
    int puddles = 1, dirt = 1, mist = 1, rain = 1;
    int skyline = 1, filter = 1, perspective = 1, crinkles = 1;

    AENG_get_detail_levels(&stars, &shadows, &moon_refl, &people_refl,
        &puddles, &dirt, &mist, &rain,
        &skyline, &filter, &perspective, &crinkles);

    SettingsDetails d = {};
    d.shadows = (shadows != 0);
    d.moon_reflection = (moon_refl != 0);
    d.people_reflection = (people_refl != 0);
    d.puddles = (puddles != 0);
    d.rain = (rain != 0);
    d.mist = (mist != 0);
    d.stars = (stars != 0);
    d.skyline = (skyline != 0);
    d.dirt = (dirt != 0);
    d.crinkles = (crinkles != 0);
    d.filter = (filter != 0);
    return d;
}

void SETTINGS_set_details(const SettingsDetails& details)
{
    // Preserve dead perspective flag untouched.
    int cur_perspective = 1;
    AENG_get_detail_levels(nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, nullptr, nullptr,
        nullptr, nullptr, &cur_perspective, nullptr);

    AENG_set_detail_levels(
        details.stars ? 1 : 0,
        details.shadows ? 1 : 0,
        details.moon_reflection ? 1 : 0,
        details.people_reflection ? 1 : 0,
        details.puddles ? 1 : 0,
        details.dirt ? 1 : 0,
        details.mist ? 1 : 0,
        details.rain ? 1 : 0,
        details.skyline ? 1 : 0,
        details.filter ? 1 : 0,
        cur_perspective,
        details.crinkles ? 1 : 0);
}

// ---- Controls (live) -------------------------------------------------------

float SETTINGS_get_mouse_sensitivity(void)
{
    return CAM_mouse_orbit_sensitivity();
}

void SETTINGS_set_mouse_sensitivity(float sens)
{
    sens = clamp_float(sens, SETTINGS_SENS_MIN, SETTINGS_SENS_MAX);
    OC_CONFIG_set_float("mouse", "camera_orbit_sensitivity", sens);
    CAM_reload_look_sensitivity();
}

bool SETTINGS_get_mouse_invert_y(void)
{
    return CAM_mouse_invert_y();
}

void SETTINGS_set_mouse_invert_y(bool invert)
{
    OC_CONFIG_set_bool("mouse", "camera_orbit_invert_y", invert);
    CAM_reload_look_sensitivity();
}

float SETTINGS_get_gamepad_sensitivity(void)
{
    return CAM_gamepad_orbit_sensitivity();
}

void SETTINGS_set_gamepad_sensitivity(float sens)
{
    sens = clamp_float(sens, SETTINGS_SENS_MIN, SETTINGS_SENS_MAX);
    OC_CONFIG_set_float("gamepad", "camera_orbit_sensitivity", sens);
    CAM_reload_look_sensitivity();
}

bool SETTINGS_get_gamepad_invert_y(void)
{
    return CAM_gamepad_invert_y();
}

void SETTINGS_set_gamepad_invert_y(bool invert)
{
    OC_CONFIG_set_bool("gamepad", "camera_orbit_invert_y", invert);
    CAM_reload_look_sensitivity();
}

float SETTINGS_get_gameplay_deadzone(void)
{
    return OC_CONFIG_get_float("gamepad", "gameplay_stick_deadzone",
        SETTINGS_GAMEPLAY_DZ_DEFAULT, SETTINGS_GAMEPLAY_DZ_MIN, SETTINGS_GAMEPLAY_DZ_MAX);
}

void SETTINGS_set_gameplay_deadzone(float frac)
{
    frac = clamp_float(frac, SETTINGS_GAMEPLAY_DZ_MIN, SETTINGS_GAMEPLAY_DZ_MAX);
    OC_CONFIG_set_float("gamepad", "gameplay_stick_deadzone", frac);
    input_frame_reload_deadzones();
}

float SETTINGS_get_menu_deadzone(void)
{
    return OC_CONFIG_get_float("gamepad", "menu_stick_deadzone",
        SETTINGS_MENU_DZ_DEFAULT, SETTINGS_MENU_DZ_MIN, SETTINGS_MENU_DZ_MAX);
}

void SETTINGS_set_menu_deadzone(float frac)
{
    frac = clamp_float(frac, SETTINGS_MENU_DZ_MIN, SETTINGS_MENU_DZ_MAX);
    OC_CONFIG_set_float("gamepad", "menu_stick_deadzone", frac);
    input_frame_reload_deadzones();
}

// ---- Audio (live) ----------------------------------------------------------

void SETTINGS_get_audio_volumes(float* out_fx, float* out_amb, float* out_mus)
{
    if (out_fx)
        *out_fx = OC_CONFIG_get_float("audio", "fx_volume", SETTINGS_VOL_DEFAULT, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);
    if (out_amb)
        *out_amb = OC_CONFIG_get_float("audio", "ambient_volume", SETTINGS_VOL_DEFAULT, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);
    if (out_mus)
        *out_mus = OC_CONFIG_get_float("audio", "music_volume", SETTINGS_VOL_DEFAULT, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);
}

void SETTINGS_set_audio_volumes(float fx, float amb, float mus)
{
    fx = clamp_float(fx, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);
    amb = clamp_float(amb, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);
    mus = clamp_float(mus, SETTINGS_VOL_MIN, SETTINGS_VOL_MAX);

    OC_CONFIG_set_float("audio", "fx_volume", fx);
    OC_CONFIG_set_float("audio", "ambient_volume", amb);
    OC_CONFIG_set_float("audio", "music_volume", mus);
    MFX_set_volumes_float(fx, amb, mus);
}

// ---- Game (live) -----------------------------------------------------------

bool SETTINGS_get_scanner_follows(void)
{
    return OC_CONFIG_get_int("game", "scanner_follows", 0) != 0;
}

void SETTINGS_set_scanner_follows(bool follows_character)
{
    OC_CONFIG_set_bool("game", "scanner_follows", follows_character);
    PANEL_scanner_poo = follows_character ? 1 : 0;
}

bool SETTINGS_get_play_movie(void)
{
    return OC_CONFIG_get_int("movie", "play_movie", 1) != 0;
}

void SETTINGS_set_play_movie(bool play)
{
    OC_CONFIG_set_bool("movie", "play_movie", play);
}
