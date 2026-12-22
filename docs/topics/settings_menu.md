# Unified Settings Menu & Configurable FOV

Documented: 2026-12-22

A unified 5-tab **Settings** menu accessible from both the **Main Menu** (`Options`) and the **Pause Menu** (`Settings`). It exposes OpenChaos's existing JSON configuration keys in-game, adds runtime **Field of View** scaling and optional **Ultrawide** aspect unlock, updates live settings immediately without a restart, and provides a safe **Apply & Restart** staging flow for display mode, windowed resolution, and language changes.

## Enabling it

Behind the compile-time feature flag `ext_settings_menu` in `new_game/src/feature_flags.h` and `new_game/src/feature_flags.cpp` (enabled in GamesDevProjects builds).

- **When `ext_settings_menu = true`:** Main Menu `Options` opens the unified 5-tab Settings screen (`FE_SETTINGS`), Pause Menu adds a `SETTINGS` row (`GAMEMENU_MENU_TYPE_SETTINGS`), and runtime FOV (`video.fov_scale`) and ultrawide unlock (`video.ultrawide_unlock`) are active.
- **When `ext_settings_menu = false`:** all UI hooks are no-ops, Main Menu `Options` opens the original `FE_CONFIG` screen, Pause Menu keeps its pre-feature items and spacing, FOV uses compile-time `OC_FOV_MULTIPLIER` (`1.0f`), and the `18:9` upper aspect clamp (`FOV_CAP_ASPECT`) stays unconditionally enforced.

## Entry points and controls

- **Main Menu:** select **Options** (`FE_CONFIG` is intercepted and redirected to `FE_SETTINGS = 21`).
- **Pause Menu:** select **SETTINGS** (`SETTINGS_PAUSE_WORD_SENTINEL = 251`, opening `GAMEMENU_MENU_TYPE_SETTINGS = 8`). The Pause Menu uses a more translucent backdrop (`0xA80A1018` vs `0xC80A1018` in the Main Menu) so live changes to FOV, ultrawide aspect, render scale, FXAA, CRT effect, and graphics detail toggles are visible immediately on the 3D city behind the panel.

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

`build_defaults_and_migrate()` in `new_game/src/engine/io/oc_config.cpp` initializes `video.fov_scale` (`1.0`) and `video.ultrawide_unlock` (`false`), and `OC_CONFIG_set_bool()` guarantees that boolean keys (including `ultrawide_unlock`) are serialized as native JSON booleans (`true`/`false`) even in pre-existing config files.

## Tabs and settings reference

### Video (9 rows)

| Label | Config key | Type / Range / Presets | Default | Apply mode |
|---|---|---|---|---|
| Display Mode | `video.fullscreen` | `bool` (`Fullscreen` / `Windowed`) | `true` | Restart-staged (Main Menu only) |
| Windowed Resolution | `video.windowed_width`, `video.windowed_height` | Enumerated physical SDL3 modes + presets (`>= 640x480`, `<= desktop`) | `640 x 480` | Restart-staged (Main Menu only; clears `video.windowed_maximized = false`) |
| Render Scale | `video.render_scale` | `float` `0.25`–`1.00`, step `0.05` (`25%`–`100%`) | `1.00` | Live (`ge_resize_display()`) |
| Field of View | `video.fov_scale` | `float` `0.75`–`1.40`, step `0.05` (`0.75x`–`1.40x`) | `1.00` | Live (`AENG_lens` + `POLY_our_zoom` / `POLY_sprite_scale`) |
| Aspect Ratio Limit | `video.ultrawide_unlock` | `bool` (`18:9 Cap` / `Unlocked`) | `false` | Live (`ge_resize_display()`; portrait floor `FOV_MIN_ASPECT` remains enforced) |
| FPS Limit | `video.fps_cap` | `int`: `30, 60, 75, 90, 120, 144, 165, 240, 300, Unlimited (0)` | `300` | Live (`g_render_fps_cap`; custom JSON values preserved until stepped) |
| VSync | `video.vsync` | `bool` (`On` / `Off`) | `true` | Live (`sdl3_gl_configure_vsync()`) |
| Antialiasing (FXAA) | `video.antialiasing` | `bool` (`On` / `Off`) | `true` | Live (`composition_set_aa()`) |
| CRT Effect | `video.crt_effect` | `bool` (`On` / `Off`) | `false` | Live (`g_crt_enabled`) |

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

### Controls (6 rows)

| Label | Config key | Type / Range | Default | Apply mode |
|---|---|---|---|---|
| Mouse Sensitivity | `mouse.camera_orbit_sensitivity` | `float` `0.00`–`1.00`, step `0.05` | `0.40` | Live (`CAM_reload_look_sensitivity()`) |
| Mouse Invert Y | `mouse.camera_orbit_invert_y` | `bool` | `false` | Live (`CAM_reload_look_sensitivity()`) |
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

### Game (2–3 rows)

| Label | Config key | Type / Values | Default | Apply mode |
|---|---|---|---|---|
| Scanner Tracking | `game.scanner_follows` | `bool` (`Camera` / `Character`) | `false` (`Camera`) | Live (`PANEL_scanner_poo`) |
| Intro Movies | `movie.play_movie` | `bool` (`On` / `Off`) | `true` | Immediate write (used on startup / movie playback) |
| Language | `localization.mod` | `string` (`""` = `English` or mod folder) | `""` | Restart-staged (Main Menu only; shown only when `ext_localization_mods = true`) |

## Restart-staging flow and resolution list

Window-level settings (`Display Mode`, `Windowed Resolution`) and `Language` apply via `HOST_request_restart()` rather than recreating the SDL/OpenGL window live. On Windows 11 / NVIDIA systems, OpenChaos intentionally runs fullscreen as a borderless desktop window with a `+1px` pad (working around SDL #12791); restarting cleanly avoids DWM, HiDPI, and cursor-capture edge cases and reuses the proven localization restart path.

1. When entering Settings in the Main Menu, the UI snapshots `orig_fullscreen`, `orig_win_w`/`orig_win_h`, and `orig_lang_idx` into staged copies (`staged_*`). Editing these rows never writes to `OpenChaos.config.json` immediately.
2. Modified restart-required rows are highlighted in gold with a `[Restart]` tag, and a gold banner (`Restart required for highlighted changes`) appears above the footer with a focusable **Apply & Restart** button.
3. Pressing Confirm on a modified restart-required row, or pressing `Esc` / Cancel while staged changes exist, opens an in-panel confirmation modal with **Apply & Restart** and **Discard & Back**.
4. Confirming **Apply & Restart** writes only the changed staged keys (also clearing `video.windowed_maximized = false` whenever the windowed resolution changes or Display Mode switches to Windowed so `SetupHost()` honors the chosen size), calls `HOST_request_restart()`, and returns `FE_NO_REALLY_QUIT`. Choosing **Discard & Back** leaves `OpenChaos.config.json` untouched for staged fields while keeping any live edits that were already applied.

The windowed resolution list (`SETTINGS_build_resolution_list()`) queries `sdl3_display_get_resolutions()` (`SDL_GetDisplayForWindow` / `SDL_GetPrimaryDisplay`, `SDL_GetDesktopDisplayMode`, and `SDL_GetFullscreenDisplayModes` converted to physical pixels), filters modes to `>= 640x480` and `<= desktop`, merges common standard presets (`640x480` up to `3840x2160`) that fit the desktop, inserts the currently configured `(windowed_width, windowed_height)` so hand-edited sizes remain visible, and sorts/deduplicates the result.

## Pause Menu Disabled fields

In the Pause Menu (`in_pause == true`), restarting mid-mission would discard unsaved mission progress. Accordingly:

- **Display Mode**, **Windowed Resolution**, and **Language** are rendered in muted grey (`COL_MUTED`), ignore Left/Right/Confirm edits, and show the footer hint: `Available in Main Menu only (requires restart).`
- All other rows (live Video, Graphics, Controls, Audio, and live Game settings) remain fully interactive over the live 3D scene.
- In the Main Menu (`in_pause == false`), **Windowed Resolution** is also disabled while staged Display Mode is `Fullscreen`, showing the hint: `Switch Display Mode to Windowed to select resolution.`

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
| Config | `engine/io/oc_config.h/.cpp` | Add `fov_scale` and `ultrawide_unlock` defaults/migration and `OC_CONFIG_set_bool()`. |
| FOV & Graphics | `engine/graphics/pipeline/aeng.cpp`, `poly.cpp`, `poly_render.h/.cpp` | Use `SETTINGS_get_fov_scale()`; extend `AENG_get`/`set_detail_levels()` for `stars`, `moon_reflection`, `people_reflection`, and `filter`; add guarded `POLY_reinit_render_states()`. |
| Ultrawide & FXAA | `backend_opengl/game/core.cpp`, `postprocess/composition.h/.cpp` | Gate `FOV_CAP_ASPECT` clamp on `!SETTINGS_get_ultrawide_unlock()` (keeping `FOV_MIN_ASPECT` unconditional); add `composition_set_aa()` / `composition_get_aa()`. |
| Display & Input | `engine/platform/sdl3_bridge.h/.cpp`, `camera/look_sensitivity.h/.cpp`, `engine/input/input_frame.h/.cpp` | Add `sdl3_display_get_resolutions()`, `CAM_reload_look_sensitivity()`, `input_frame_reload_deadzones()`, and wire `s_gameplay_deadzone_raw` into `apply_stick_deadzone()`. |
| Live Audio | `engine/audio/mfx_globals.h`, `mfx.h/.cpp` | Store unscaled `base_gain` on `MFX_Voice` and add `MFX_set_volumes_float()` to update active OpenAL sources live. |
| Main Menu | `ui/frontend/frontend.h/.cpp` | Add `FE_SETTINGS` (`21`) and 1-line `SETTINGS_frontend_*` hooks. |
| Pause Menu | `ui/menus/gamemenu_globals.h`, `gamemenu.cpp`, `missions/quicksave.cpp`, `achievements/achievements_ui.cpp` | Widen `GAMEMENU_Menu::word[]` to `GAMEMENU_MAX_WORDS = 10`, add `GAMEMENU_MENU_TYPE_SETTINGS` (`8`), use 30 px compact row pitch for 8 pause items above `QUICKSAVE_draw_menu_body()`, and wire `SETTINGS_pause_*` hooks. |
| Localization | `tools/localization_testmod/make_testmod.py` | Scan `src/settings/settings_ui.cpp` and `settings_core.cpp` for `LOC_own*` literals. |

## Localization compatibility

Every user-facing string in `new_game/src/settings/` is a static string literal routed through `LOC_own(...)` (`FONT2D`) or `LOC_own_menu(...)` (`MENUFONT`). `tools/localization_testmod/make_testmod.py` automatically discovers all strings from `src/settings/settings_ui.cpp` and `settings_core.cpp` via `read_settings_strings()`.

## Out of scope (non-goals)

- **No true exclusive fullscreen mode:** OpenChaos uses borderless desktop fullscreen to avoid the Windows 11 / NVIDIA GL bug (SDL #12791).
- **No live window recreation:** Display Mode and Windowed Resolution intentionally apply on restart.
- **No Draw Distance slider:** raising `CurDrawDistance` requires separate work on spawn radii, far facets, and map-edge bounds.
- **No key/gamepad rebinding UI:** bindings remain defined in `act_*.h`.
- **No mouse cursor interaction inside the Settings menu:** consistent with all other OpenChaos menus.
- **`original_game/` is never modified.**
