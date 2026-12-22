# Unified Settings Menu & Configurable FOV

Documented: 2026-12-22

A unified 5-tab **Settings** menu accessible from both the **Main Menu** (`Options`) and the **Pause Menu** (`Settings`). It exposes OpenChaos's existing JSON configuration keys in-game, adds runtime **Field of View** scaling, optional **Ultrawide** aspect unlock, canonical display modes (**Borderless**, Windows-only **Borderless (Live)**, **Fullscreen**, **Windowed**), **Control Scheme** switching (**Modern** / **Classic 1999**), a 3-column **Key Bindings** sub-view with read-only Xbox/PlayStation gamepad icons, and a **Game → About** screen with clickable project and attribution links. Live settings update immediately without a restart, while display mode, resolution, and language changes use a safe **Apply & Restart** staging flow. For full details on KBM rebinding, Classic 1999 controls, and the About screen, see [controls_and_keybinds.md](controls_and_keybinds.md).

## Enabling it

Behind the compile-time feature flag `ext_settings_menu` in `new_game/src/feature_flags.h` and `new_game/src/feature_flags.cpp` (enabled in Basov Works builds).

- **When `ext_settings_menu = true`:** Main Menu `Options` opens the unified 5-tab Settings screen (`FE_SETTINGS`), Pause Menu adds a `SETTINGS` row (`GAMEMENU_MENU_TYPE_SETTINGS`), Exclusive Fullscreen (`video.exclusive_fullscreen`) and Windows `Borderless (Live)` (`video.borderless_live`) are honored, and runtime FOV (`video.fov_scale`) and ultrawide unlock (`video.ultrawide_unlock`) are active.
- **When `ext_settings_menu = false`:** all UI hooks are no-ops, Main Menu `Options` opens the original `FE_CONFIG` screen, Pause Menu keeps its pre-feature items and spacing, `video.exclusive_fullscreen` and `video.borderless_live` are treated as `false` (Borderless / Windowed only), FOV uses compile-time `OC_FOV_MULTIPLIER` (`1.0f`), and the `18:9` upper aspect clamp (`FOV_CAP_ASPECT`) stays unconditionally enforced.

## Entry points and controls

- **Main Menu:** select **Options** (`FE_CONFIG` is intercepted and redirected to `FE_SETTINGS = 21`).
- **Pause Menu:** select **SETTINGS** (`SETTINGS_PAUSE_WORD_SENTINEL = 251`, opening `GAMEMENU_MENU_TYPE_SETTINGS = 6`). The Pause Menu uses a more translucent backdrop (`0xA80A1018` vs `0xC80A1018` in the Main Menu) so live changes to FOV, ultrawide aspect, render scale, FXAA, CRT effect, and graphics detail toggles are visible immediately on the 3D city behind the panel.

Navigation works with both keyboard and gamepad (no mouse cursor interaction, matching `achievements_ui.cpp` and the rest of OpenChaos's menus):

- **Up / Down** (arrows, `W`/`S`, D-Pad, left stick): move between rows, tab bar, and (when staged changes exist) the `Apply & Restart` bar.
- **Left / Right** (arrows, `A`/`D`, D-Pad, left stick): adjust the focused setting, or switch tabs when the tab bar is focused.
- **`Q` / `E`** or **`LB` / `RB` (`L1` / `R1`)**: switch tabs directly from anywhere in the list.
- **`PageUp` / `PageDown`, `Home` / `End`**: jump across long tabs.
- **Confirm** (`Enter` / `Space` / gamepad Confirm): toggle boolean rows, open the restart modal on a modified restart-required row, or activate the focused `Apply & Restart` bar.
- **Cancel** (`Esc` / gamepad Cancel): return to the previous menu, or open the `Apply & Restart` / `Discard & Back` modal in the Main Menu if staged changes are pending.

## Configuration file location and persistence

All settings persist to `OpenChaos.config.json` in the OS per-user data folder:

- **Windows:** `%APPDATA%\OpenChaos\OpenChaos.config.json`
- **macOS:** `~/Library/Application Support/OpenChaos/OpenChaos.config.json`
- **Linux:** `~/.local/share/OpenChaos/OpenChaos.config.json`

`build_defaults_and_migrate()` in `new_game/src/engine/io/oc_config.cpp` initializes `video.exclusive_fullscreen` (`false`), `video.borderless_live` (`false`), `video.fullscreen_width` (`0`), `video.fullscreen_height` (`0`), `video.fov_scale` (`1.0`), `video.ultrawide_unlock` (`false`), and the `controls`, `keybinds_modern`, and `keybinds_classic` sections, and `OC_CONFIG_set_bool()` guarantees that boolean keys (including `exclusive_fullscreen`, `borderless_live`, and `ultrawide_unlock`) are serialized as native JSON booleans (`true`/`false`) even in pre-existing config files.

## Tabs and settings reference

### Video (9 rows)

| Label | Config key | Type / Range / Presets | Default | Apply mode |
|---|---|---|---|---|
| Display Mode | `video.fullscreen`, `video.exclusive_fullscreen`, `video.borderless_live` | `Borderless` (`true`/`false`/`false`), `Borderless (Live)` (`true`/`false`/`true`, Windows only), `Fullscreen` (`true`/`true`/`false`), `Windowed` (`false`/`false`/`false`) | `Borderless` | Restart-staged (Main Menu only) |
| Resolution | `video.fullscreen_width`, `video.fullscreen_height` / `video.windowed_width`, `video.windowed_height` | Fullscreen: raw hardware SDL3 modes (`0x0` = desktop native). Windowed: hardware modes + presets (`>= 640x480`, `<= desktop`). Disabled in Borderless and Borderless (Live) (displays `Native Desktop`) | `0 x 0` (FS) / `640 x 480` (Win) | Restart-staged (Main Menu only; independent FS & Windowed sizes; clears `video.windowed_maximized = false` in Windowed) |
| Render Scale | `video.render_scale` | `float` `0.25`–`1.00`, step `0.05` (`25%`–`100%`) | `1.00` | Live (`ge_resize_display()`) |
| Field of View | `video.fov_scale` | `float` `0.75`–`1.40`, step `0.05` (`0.75x`–`1.40x`) | `1.00` | Live (`AENG_lens` + `POLY_our_zoom` / `POLY_sprite_scale`) |
| Aspect Ratio Limit | `video.ultrawide_unlock` | `bool` (`18:9 Cap` / `Unlocked`) | `false` | Live (`ge_resize_display()`; portrait floor `FOV_MIN_ASPECT` remains enforced) |
| FPS Limit | `video.fps_cap` | `int`: `30, 60, 75, 90, 120, 144, 165, 240, 300, Unlimited (0)` | `300` | Live (`g_render_fps_cap`; custom JSON values preserved until stepped) |
| VSync | `video.vsync` | `bool` (`On` / `Off`) | `true` | Live (`sdl3_gl_configure_vsync()`: driver VSync in Borderless/Fullscreen, `DwmFlush` in Borderless (Live)/Windowed on Windows) |
| Antialiasing (FXAA) | `video.antialiasing` | `bool` (`On` / `Off`) | `true` | Live (`composition_set_aa()`) |
| CRT Effect | `video.crt_effect` | `bool` (`On` / `Off`) | `false` | Live (`g_crt_enabled`) |

Custom **Field of View** applies to gameplay only; scripted cutscenes, conversations, and playcuts always render at `1.0x` so original camera framing is preserved.

### Graphics (11 rows)

All Graphics toggles persist immediately and apply live through `AENG_get_detail_levels()` / `AENG_set_detail_levels()`. The legacy dead `video.detail_perspective` flag is intentionally omitted from the UI and preserved untouched.

| Label | Config key | Default | Notes |
|---|---|---|---|
| Shadows | `video.detail_shadows` | `true` | Dynamic character and object shadows |
| Moon Reflection | `video.detail_moon_reflection` | `true` | Moonlight reflection on water |
| People Reflection | `video.detail_people_reflection` | `true` | Character reflections in puddles and water |
| Puddles | `video.detail_puddles` | `true` | Reflective rain puddles |
| Rain | `video.detail_rain` | `true` | Rain weather particles |
| Mist | `video.detail_mist` | `true` | Atmospheric street mist and fog |
| Stars | `video.detail_stars` | `true` | Night sky starfield |
| Skyline | `video.detail_skyline` | `true` | Distant city skyline backdrop |
| Dirt & Debris | `video.detail_dirt` | `true` | Blowing leaves, papers, and street debris |
| Wall Crinkles | `video.detail_crinkles` | `true` | 3D relief detail on building facades |
| Texture Filtering | `video.detail_filter` | `true` (`Bilinear`) | `Bilinear` / `Nearest`; calls `POLY_reinit_render_states()` (safe in Main Menu when `RenderStates_OK == 0`) |

### Controls (8 rows)

| Label | Config key | Type / Range | Default | Apply mode |
|---|---|---|---|---|
| Control Scheme | `controls.scheme` | `Modern` / `Classic` | `Modern` | Live (`KEYBINDS_set_scheme()`; Classic disables Mouse Sensitivity & Invert Y) |
| Key Bindings... | `keybinds_modern`, `keybinds_classic` | Sub-view (`Edit >`) | Scheme defaults | Live (opens 3-column Key Bindings screen; see [controls_and_keybinds.md](controls_and_keybinds.md)) |
| Mouse Sensitivity | `mouse.camera_orbit_sensitivity` | `float` `0.00`–`1.00`, step `0.05` | `0.40` | Live (`CAM_reload_look_sensitivity()`; disabled in Classic) |
| Mouse Invert Y | `mouse.camera_orbit_invert_y` | `bool` | `false` | Live (`CAM_reload_look_sensitivity()`; disabled in Classic) |
| Gamepad Sensitivity | `gamepad.camera_orbit_sensitivity` | `float` `0.00`–`1.00`, step `0.05` | `0.40` | Live (`CAM_reload_look_sensitivity()`) |
| Gamepad Invert Y | `gamepad.camera_orbit_invert_y` | `bool` | `false` | Live (`CAM_reload_look_sensitivity()`) |
| Gamepad Stick Deadzone | `gamepad.gameplay_stick_deadzone` | `float` `0.00`–`0.50`, step `0.05` | `0.25` | Live (`input_frame_reload_deadzones()`, applied by `apply_stick_deadzone()`) |
| Gamepad Menu Deadzone | `gamepad.menu_stick_deadzone` | `float` `0.10`–`0.50`, step `0.05` | `0.25` | Live (`input_frame_reload_deadzones()`) |

### Audio (3 rows)

| Label | Config key | Type / Range | Default | Apply mode |
|---|---|---|---|---|
| SFX Volume | `audio.fx_volume` | `float` `0.00`–`1.00`, step `0.05` | `1.00` | Live (`MFX_set_volumes_float()`) |
| Ambient Volume | `audio.ambient_volume` | `float` `0.00`–`1.00`, step `0.05` | `1.00` | Live (`MFX_set_volumes_float()`) |
| Music Volume | `audio.music_volume` | `float` `0.00`–`1.00`, step `0.05` | `1.00` | Live (`MFX_set_volumes_float()`) |

`MFX_Voice` stores an unscaled `base_gain` so `MFX_set_volumes_float()` can update `AL_GAIN` on every active OpenAL source immediately, including while paused.

### Game (3–4 rows)

| Label | Config key | Type / Values | Default | Apply mode |
|---|---|---|---|---|
| Scanner Tracking | `game.scanner_follows` | `bool` (`Camera` / `Character`) | `false` (`Camera`) | Live (`PANEL_scanner_poo`) |
| Intro Movies | `movie.play_movie` | `bool` (`On` / `Off`) | `true` | Immediate write (used on startup / movie playback) |
| Language | `localization.mod` | `string` (`""` = `English` or mod folder) | `""` | Restart-staged (Main Menu only; shown only when `ext_localization_mods = true`) |
| About... | — | Sub-view (`Open >`) | — | Opens shared About screen with version, GitHub/Boosty/YouTube links, and source attributions via `SDL_OpenURL()` |

## Display modes, VSync strategy, and restart-staging flow

Clean **Borderless** (`SDL_WINDOW_FULLSCREEN`, `nullptr` mode) is the default on all platforms, alongside **Fullscreen** (Exclusive), **Windowed**, and an optional Windows-only **Borderless (Live)** mode for live OS screenshots and window capture without driver tweaks:

- **Borderless** (`video.fullscreen: true`, `video.exclusive_fullscreen: false`, `video.borderless_live: false`): default mode; calls `SDL_SetWindowFullscreenMode(win, nullptr)` at the desktop resolution. Adjust internal resolution via **Render Scale**.
- **Borderless (Live)** *(Windows only; `video.fullscreen: true`, `video.exclusive_fullscreen: false`, `video.borderless_live: true`)*: creates a non-fullscreen `SDL_WINDOW_BORDERLESS` window sized `(mode->w, mode->h + 1)` positioned at `(bounds.x, bounds.y - 1)` so NVIDIA drivers keep it DWM-composited instead of promoting it to direct scan-out (allowing `PrintScreen`, `Win+Shift+S`, Discord window capture, and streaming to capture live frames without changing driver settings). Placing the extra 1 logical pixel off-screen above the top edge avoids any horizontal bleed onto adjacent monitors, while `sdl3_window_get_drawable_size()` subtracts the density-scaled 1px from drawable height so OpenGL's bottom-left `glViewport(0, 0, W, H)` maps 1:1 to visible screen pixels. Ignored on non-Windows platforms (treated as clean Borderless).
- **Fullscreen** (`video.fullscreen: true`, `video.exclusive_fullscreen: true`, `video.borderless_live: false`): matches `(video.fullscreen_width, video.fullscreen_height)` (or desktop native when `0 x 0`) against `SDL_GetFullscreenDisplayModes()`, choosing the matching physical-pixel mode with the highest refresh rate, and calls `SDL_SetWindowFullscreenMode(win, &matched_mode)`. If no hardware mode matches or setting the mode fails, it safely falls back to Borderless (`nullptr`).
- **Windowed** (`video.fullscreen: false`): resizable desktop window sized to `(video.windowed_width, video.windowed_height)` physical pixels (or CLI `--windowed` / `--width` / `--height` overrides).

**VSync strategy (`sdl3_gl_configure_vsync()`):**

- **VSync Off:** `SDL_GL_SetSwapInterval(0)`, no `DwmFlush()`.
- **VSync On in Borderless / Fullscreen:** driver VSync `SDL_GL_SetSwapInterval(1)`, no `DwmFlush()`.
- **VSync On in Borderless (Live) / Windowed (Windows):** `SDL_GL_SetSwapInterval(0)` + `DwmFlush()` on swap, preserving WDDM-throttle hang avoidance on affected NVIDIA hardware in DWM-composited windows. Non-Windows platforms use `SDL_GL_SetSwapInterval(1)` in all modes.

> **Windows 11 + NVIDIA PrintScreen / Snipping Tool tip:** if you prefer clean **Borderless** over **Borderless (Live)** and still want OS PrintScreen / Snipping Tool captures to stay live on NVIDIA, open **NVIDIA Control Panel -> Manage 3D Settings** and set **Vulkan/OpenGL present method** to **Prefer layered on DXGI Swapchain**. Or simply switch **Display Mode** to **Borderless (Live)** in Settings.

Window-level settings (`Display Mode`, `Resolution`) and `Language` apply via `HOST_request_restart()` rather than recreating the SDL/OpenGL window live, avoiding DWM, HiDPI, and cursor-capture edge cases while reusing the proven localization restart path:

1. When entering Settings in the Main Menu, the UI snapshots `orig_display_mode`, `orig_fs_w`/`orig_fs_h`, `orig_win_w`/`orig_win_h`, and `orig_lang_idx` into independent staged copies (`staged_*`). Editing these rows never writes to `OpenChaos.config.json` immediately, and switching between `Fullscreen` and `Windowed` keeps each mode's resolution independent.
2. Modified restart-required rows are highlighted in gold with a `[Restart]` tag, and a gold banner (`Restart required for highlighted changes`) appears above the footer with a focusable **Apply & Restart** button.
3. Pressing Confirm on a modified restart-required row, or pressing `Esc` / Cancel while staged changes exist, opens an in-panel confirmation modal with **Apply & Restart** and **Discard & Back**.
4. Confirming **Apply & Restart** writes only the changed staged keys (never clobbering `fullscreen_width`/`fullscreen_height` when resizing Windowed or vice versa, and clearing `video.windowed_maximized = false` whenever the windowed resolution changes or Display Mode switches to Windowed so `SetupHost()` honors the chosen size), calls `HOST_request_restart()`, and returns `FE_NO_REALLY_QUIT`. Choosing **Discard & Back** leaves `OpenChaos.config.json` untouched for staged fields while keeping any live edits that were already applied.

Two resolution lists back the **Resolution** row:

- **Fullscreen (`SETTINGS_build_fullscreen_resolution_list()`):** queries `sdl3_display_get_fullscreen_resolutions()` (raw hardware modes from `SDL_GetFullscreenDisplayModes()` converted to physical pixels, `>= 640x480`), preserving any explicit configured `(fullscreen_width, fullscreen_height)` until changed.
- **Windowed (`SETTINGS_build_windowed_resolution_list()`):** queries `sdl3_display_get_resolutions()`, filters modes to `>= 640x480` and `<= desktop`, merges common standard presets (`640x480` up to `3840x2160`) that fit the desktop, and preserves the currently configured `(windowed_width, windowed_height)`.

## Pause Menu Disabled fields

In the Pause Menu (`in_pause == true`), restarting mid-mission would discard unsaved mission progress. Accordingly:

- **Display Mode**, **Resolution**, and **Language** are rendered in muted grey (`COL_MUTED`), ignore Left/Right/Confirm edits, and show the footer hint: `Available in Main Menu only (requires restart).` When Display Mode is `Borderless` or `Borderless (Live)`, **Resolution** displays `Native Desktop` instead of a numeric resolution.
- All other rows (live Video, Graphics, Controls, Audio, and live Game settings) remain fully interactive over the live 3D scene.
- In the Main Menu (`in_pause == false`), **Resolution** is also disabled while staged Display Mode is `Borderless` or `Borderless (Live)`, displaying `Native Desktop` and showing the hint: `Borderless uses desktop resolution (use Render Scale).` Focusing **Display Mode** while staged or active as `Borderless (Live)` shows: `Borderless for screenshots & live capture. Applies on restart.`

## Minimal-invasion architecture

All new feature logic and UI live inside a self-contained module under `new_game/src/settings/`:

- `settings.h` — thin public hook and runtime-accessor header included by engine files (`SETTINGS_PAUSE_WORD_SENTINEL = 251`, `SETTINGS_get_fov_scale`, `SETTINGS_get_ultrawide_unlock`, `SETTINGS_frontend_*`, `SETTINGS_pause_*`).
- `settings_internal.h` — internal core↔UI API, limits, defaults, and step constants.
- `settings_core.cpp` — cached runtime video accessors, live setters, resolution list builder, and staged restart persistence.
- `settings_ui.cpp` — shared 5-tab UI in `640x480` virtual coordinates rendered with `PANEL_draw_quad` + `FONT2D` inside `PolyPage::UIModeScope(CENTER_CENTER)` (following `achievements_ui.cpp`).

Outside `new_game/src/settings/`, edits are restricted to compact hook and setter touch-points:

| Area | Files | Purpose |
|---|---|---|
| Build & flag | `new_game/CMakeLists.txt`, `feature_flags.h/.cpp` | Compile `settings_core.cpp`/`settings_ui.cpp`; add `ext_settings_menu`. |
| Config | `engine/io/oc_config.h/.cpp` | Add `exclusive_fullscreen`, `borderless_live`, `fullscreen_width`, `fullscreen_height`, `fov_scale`, `ultrawide_unlock`, `controls`, `keybinds_modern`, and `keybinds_classic` defaults/migration and `OC_CONFIG_set_bool()`. |
| Keybinds | `keybinds/keybinds.h`, `keybinds_core.cpp` | Modern (24-action) & Classic 1999 (16-key) KBM rebinding, conflict swap, and JSON persistence (see [controls_and_keybinds.md](controls_and_keybinds.md)). |
| FOV & Graphics | `engine/graphics/pipeline/aeng.h/.cpp`, `poly.h/.cpp`, `poly_render.h/.cpp` | Apply `SETTINGS_get_fov_scale()` to gameplay only (passing `fov_scale` into `POLY_camera_set()`, `1.0x` in cutscenes/conversations/playcuts); extend `AENG_get`/`set_detail_levels()` for `stars`, `moon_reflection`, `people_reflection`, and `filter`; add guarded `POLY_reinit_render_states()`. |
| Ultrawide & FXAA | `backend_opengl/game/core.cpp`, `postprocess/composition.h/.cpp` | Gate `FOV_CAP_ASPECT` clamp on `!SETTINGS_get_ultrawide_unlock()` (keeping `FOV_MIN_ASPECT` unconditional), log display modes (including `Borderless (Live)`) in `OpenDisplay`, and add `composition_set_aa()` / `composition_get_aa()`. |
| Display & Input | `engine/platform/sdl3_bridge.h/.cpp`, `engine/platform/host.cpp`, `camera/look_sensitivity.h/.cpp`, `engine/input/input_frame.h/.cpp` | Canonical `SDL_WINDOW_FULLSCREEN` (Borderless & Exclusive mode matching), Windows-only `Borderless (Live)` (`SDL_WINDOW_BORDERLESS` at `y - 1`, `h + 1` with drawable height adjustment), `sdl3_display_get_resolutions()` / `sdl3_display_get_fullscreen_resolutions()`, `sdl3_open_url()` (`SDL_OpenURL()`), mode-aware `sdl3_gl_configure_vsync()`, `CAM_reload_look_sensitivity()`, `input_frame_reload_deadzones()`, Mouse 4/5 & ISO `<>|` input, and `s_gameplay_deadzone_raw` wiring in `apply_stick_deadzone()`. |
| Live Audio | `engine/audio/mfx_globals.h`, `mfx.h/.cpp` | Store unscaled `base_gain` on `MFX_Voice` and add `MFX_set_volumes_float()` to update active OpenAL sources live. |
| Main Menu | `ui/frontend/frontend.h/.cpp` | Add `FE_SETTINGS` (`21`) and 1-line `SETTINGS_frontend_*` hooks. |
| Pause Menu | `ui/menus/gamemenu_globals.h`, `gamemenu.cpp`, `missions/quicksave.cpp`, `achievements/achievements_ui.cpp` | Widen `GAMEMENU_Menu::word[]` to `GAMEMENU_MAX_WORDS = 10`, add `GAMEMENU_MENU_TYPE_SETTINGS` (`6`, Pause Menu max 7 items after Pause Help removal), gate Pause-cancel interception on `!SETTINGS_is_capturing_input()`, and wire `SETTINGS_pause_*` hooks. |
| Localization | `tools/localization_testmod/make_testmod.py` | Scan `src/settings/settings_ui.cpp`, `settings_core.cpp`, and `src/keybinds/keybinds_core.cpp` for `LOC_own*` literals. |

## Localization compatibility

Every user-facing string in `new_game/src/settings/` and `new_game/src/keybinds/` is a static string literal routed through `LOC_own(...)` (`FONT2D`) or `LOC_own_menu(...)` (`MENUFONT`). `tools/localization_testmod/make_testmod.py` automatically discovers all strings from `src/settings/settings_ui.cpp`, `settings_core.cpp`, and `src/keybinds/keybinds_core.cpp` via `read_settings_strings()` and `read_keybinds_strings()`.

## Out of scope (non-goals)

- **No live window recreation:** Display Mode and Resolution intentionally apply on restart (`HOST_request_restart()`).
- **No Draw Distance slider:** raising `CurDrawDistance` requires separate work on spawn radii, far facets, and map-edge bounds.
- **No gamepad button rebinding:** Keyboard & Mouse bindings are fully rebindable in `Key Bindings...`; gamepad bindings remain fixed and are shown read-only via Xbox/PlayStation icons.
- **No mouse cursor interaction inside the Settings menu:** consistent with all other OpenChaos menus.
- **`original_game/` is never modified.**
