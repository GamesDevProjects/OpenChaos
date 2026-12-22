# Controls, Key Rebinding & Classic 1999 Mode

Documented: 2026-12-22

Unified Keyboard & Mouse (KBM) rebinding, a 100% authentic **Classic 1999 PC** control scheme, a 3-column **Settings → Controls → Key Bindings** screen with read-only Xbox/PlayStation gamepad icons, removal of the legacy Pause Menu **Help** screen, and the **Settings → Game → About** screen.

Per the fork's cohesive remaster policy, these features ship directly on `gamesdev/build` without a new `ext_*` compile-time feature flag (Settings UI integration stays behind the existing `ext_settings_menu` flag, enabled in GamesDevProjects builds; see [settings_menu.md](settings_menu.md)).

## Overview

- **Modern KBM Rebinding (24 actions):** 18 On-Foot actions + 6 decoupled In-Vehicle actions. Keyboard keys and mouse buttons are interchangeable, including **Mouse 4 / Mouse 5** (`MBTN_X1` / `MBTN_X2`, `INPUT_MBTN_COUNT = 5`) and the **ISO `<>|`** key (`KKEY_NONUSBACKSLASH = 0x56`).
- **Classic 1999 Controls (16 rebindable keys):** Runtime `Control Scheme: Modern / Classic` toggle in `Settings → Controls`. Restores the retail 1999 PC keyboard-only tank controls, auto-follow camera, unified `Action` button, first-person arrow look, body-cone melee targeting, `Enter` inventory cycle, digital vehicle steering, and combined brake-to-reverse pedal, plus 3 rebindable camera presets (`F5`/`F6`/`F7`).
- **Seamless Gamepad Hot-Switch:** Gamepads (Xbox / DualSense) always run OpenChaos's modern analog controls regardless of the selected KBM `Control Scheme`. Touching any gamepad input hot-switches immediately without changing Settings.
- **Pause Menu `Help` Removed:** Replaced cleanly by `Settings → Controls → Key Bindings` (with per-action footer hints and read-only Xbox/PlayStation icons). The Pause Menu drops from a maximum of 8 items to 7. Two non-tutorial mechanics previously mentioned only in Help — **Bench Sit** (`"Let the World Wait"`) and **Flying Kick** (`"Airborne Assault"`) — are now spotlighted as gameplay achievements (raising the catalog from 39 to 41).
- **Settings → Game → About:** Shared Main Menu / Pause Menu screen showing `OpenChaos v<version>`, a short project intro, clickable project links (**GitHub**, **Boosty**, **YouTube**), and upstream/original source attribution links opened in the system browser via `SDL_OpenURL()`.

## Modern KBM controls (24 rebindable actions)

Modern gameplay actions accept any non-reserved keyboard key (`KKEY_*`) or mouse button (`MBTN_LEFT`, `MBTN_MIDDLE`, `MBTN_RIGHT`, `MBTN_X1` / `Mouse 4`, `MBTN_X2` / `Mouse 5`). Vehicle controls live in their own conflict context (`KEYBIND_CTX_MODERN_CAR`), completely independent from On-Foot (`KEYBIND_CTX_MODERN_FOOT`) — including **decoupled vehicle steering** (`Steer Left` / `Steer Right`) so players can keep `W`/`S`/`A`/`D` shared across both or bind separate driving keys without conflict.

### On-Foot (`KEYBIND_CTX_MODERN_FOOT`, 18 actions)

| Action | Default KBM | Config key (`keybinds_modern`) | Gamepad (Xbox / PS) | Role |
|---|---|---|---|---|
| Move Forward | `W` | `foot_move_forward` | `LS` (vertical) | Run forward (camera-relative) |
| Move Backward | `S` | `foot_move_backward` | `LS` (vertical) | Run backward (camera-relative) |
| Move Left | `A` | `foot_move_left` | `LS` (horizontal) | Run left (camera-relative) |
| Move Right | `D` | `foot_move_right` | `LS` (horizontal) | Run right (camera-relative) |
| Jump | `Space` | `foot_jump` | `A` / `Cross` | Jump, grab ledges, or backflip while backing away |
| Sprint | `L-Shift` | `foot_sprint` | `B` / `Circle` | Hold while running to sprint |
| Stealth / Crouch | `C` | `foot_stealth` | `Y` / `Triangle` | Hold from standstill to crouch and crawl |
| Use / Interact | `F` | `foot_use` | `X` / `Square` | Enter/exit car, pick up, arrest, search (hold), wall hug, switch fight target |
| Slow Walk / Roll | `L-Ctrl` | `foot_tactical` | `LT` / `L2` | Hold to walk quietly; tap while moving to roll |
| Zoom / Back-step | `E` | `foot_aim` | `LB` / `L1` | Hold still to zoom; hold + back to walk backwards |
| Punch / Shoot | `LMB` | `foot_punch` | `RT` / `R2` | Punch, grapple, fire weapon, or pull pin & throw grenade |
| Kick | `RMB` | `foot_kick` | `RB` / `R1` | Kick, sliding kick while running, flying kick in mid-air, or stomp |
| Next Weapon | `MMB` | `foot_weapon_next` | `RS` / `R3` | Switch to next carried weapon (Mouse Wheel also scrolls weapons) |
| Pistol | `1` | `foot_weapon_pistol` | `D-Pad Up` | Draw Pistol directly |
| M16 | `2` | `foot_weapon_m16` | `D-Pad Left` | Draw M16 rifle directly |
| Shotgun | `3` | `foot_weapon_shotgun` | `D-Pad Right` | Draw Shotgun directly |
| Grenade | `4` | `foot_weapon_grenade` | `D-Pad Up + Right` | Equip Grenade directly |
| Melee / Holster | `Tilde` (`` ` ``) | `foot_weapon_melee` | `D-Pad Down` | Holster gun or cycle fists, bat, and knife |

### In-Vehicle (`KEYBIND_CTX_MODERN_CAR`, 6 actions)

| Action | Default KBM | Config key (`keybinds_modern`) | Gamepad (Xbox / PS) | Role |
|---|---|---|---|---|
| Accelerate | `W` | `car_accel` | `RT` / `R2` | Drive forward |
| Reverse | `S` | `car_reverse` | `LT` / `L2` | Slow down and reverse |
| Steer Left | `A` | `car_steer_left` | `LS` (horizontal) | Steer vehicle left |
| Steer Right | `D` | `car_steer_right` | `LS` (horizontal) | Steer vehicle right |
| Brake / Handbrake | `Space` | `car_brake` | `LB` / `L1` | Hard brake / handbrake slide turn |
| Siren | `E` | `car_siren` | `Y` / `Triangle` | Toggle emergency siren and beacon on police cars / ambulances |

### Conflict swapping, reserved keys & fixed system bindings

- **Context-scoped swap:** Binding an input already assigned to another action in the **same** conflict context swaps their bindings automatically. Cross-context reuse (e.g. `W` in both On-Foot and In-Vehicle) is allowed with no conflict.
- **Reserved keys:** `KKEY_ESCAPE` (`Esc`) and `KKEY_F1` (`F1`) are permanently reserved and rejected by both the UI capture flow and JSON loader (`KEYBINDS_is_reserved_key()`).
- **Fixed non-gameplay keys:** Menu navigation (`ACT_MENU_*`), cutscenes (`ACT_CINE_*`), developer console (`F9`, `ACT_CONS_*`), and debug/dev shortcuts (`ACT_BANG_*`, `ACT_DEV_PERF_*`, `ACT_MOD_*`) are not rebindable.
- **FONT2D-safe display names:** Because `FONT2D` lacks backtick (`` ` ``), tilde (`~`), and pipe (`|`) glyphs, `KKEY_GRAVE` displays as `Tilde` and `KKEY_NONUSBACKSLASH` displays as `<>`.
- **Reset to Defaults:** Resets only the currently active control scheme (`KEYBINDS_reset_active_scheme()`) and writes immediately to `OpenChaos.config.json`.

## Classic 1999 controls (16 rebindable keys)

Selecting **Control Scheme: Classic** in `Settings → Controls` activates an independent keyboard-only profile (`keybinds_classic`, single conflict context `KEYBIND_CTX_CLASSIC`). Capture mode accepts keyboard keys only and rejects mouse buttons as well as `Esc` / `F1`.

### Classic action catalog

| Action | Default Key | Config key (`keybinds_classic`) | Role |
|---|---|---|---|
| **Classic Controls (1999)** | | | |
| Move Forward | `Up` | `move_forward` | Run forward; accelerate in vehicle; look up in 1st-person |
| Move Backward | `Down` | `move_backward` | Walk backward; brake & reverse in vehicle; duck in fight; look down |
| Turn Left | `Left` | `turn_left` | Turn Darci left; steer left in vehicle; turn left in 1st-person |
| Turn Right | `Right` | `turn_right` | Turn Darci right; steer right in vehicle; turn right in 1st-person |
| Punch / Shoot / Gas | `Z` | `punch` | Punch, grapple, shoot, throw; also accelerates in a vehicle |
| Kick / Brake & Reverse | `X` | `kick` | Kick, slide, flying kick, stomp; also brakes and reverses in a vehicle |
| Action (Use / Sprint / Crouch) | `C` | `action` | Interact / enter-exit car / arrest; hold running to sprint; hold still to crouch |
| Jump / Roll / Siren | `Space` | `jump` | Jump, side roll (`Left`/`Right` + `Jump`), backflip (`Down` + `Jump`); siren in vehicle |
| Inventory / Next Weapon | `Enter` | `inventory` | Draw best weapon when unarmed; cycle carried weapons and fists |
| First-Person Look | `A` | `first_person` | Hold to look around in 1st-person with direction keys (`Punch` fires) |
| **Camera** | | | |
| Camera Behind | `End` | `cam_behind` | Snap camera behind Darci |
| Camera Left | `Del` | `cam_left` | Rotate camera left |
| Camera Right | `PgDn` | `cam_right` | Rotate camera right |
| Camera View 1 | `F5` | `cam_view_1` | Close / low camera preset |
| Camera View 2 | `F6` | `cam_view_2` | Medium camera preset |
| Camera View 3 | `F7` | `cam_view_3` | High / wide camera preset |

### Authentic 1999 mechanics (`KEYBINDS_is_classic_kbm_active()`)

When `CONTROL_SCHEME_CLASSIC` is selected and `active_input_device == INPUT_DEVICE_KEYBOARD_MOUSE`:

- **On-foot tank movement (`input_actions.cpp`):** `analogue = 0` and upper packed-input bits 18–31 are cleared; `Left`/`Right` drive cumulative tank turning (`player_turn_left_right`), `Up` sets `FORWARDS | MOVE`, `Down` sets `BACKWARDS`, `Left/Right + Jump` performs side rolls, and `Down + Jump` performs a backflip. All `input_virtual_axis()` reads are gated on `analogue != 0`.
- **Unified `Action` button:** Restores the original 1999 single `ACTION` button behavior across `do_an_action()`, `apply_button_input()`, and `continue_pressing_sprint()` (interact/arrest/enter-exit car, hold while running to sprint, hold from standstill to crouch).
- **First-person look & melee targeting:** Holding `First-Person Look` (`A`) uses direction keys to pan yaw/pitch (`±32` / `±13`), `Punch` fires, and releasing snaps the camera behind Darci (`FC_force_camera_behind`). Camera-based melee target overrides (`player_pick_attack_target_by_camera()`) are skipped so combat uses the original body-facing cone.
- **Auto camera & mouse suppression:** `camera_mode.cpp` returns `CAMERA_MODE_AUTO`, while `End`/`Del`/`PgDn`/`F5`/`F6`/`F7` drive `INPUT_MASK_CAM_*` and `INPUT_MASKM_CAM1..3`. `mouse_capture.cpp` suppresses cursor capture whenever `CONTROL_SCHEME_CLASSIC` is selected (including stray clicks while a gamepad is active) and syncs immediately via `mouse_capture_sync_scheme()` when toggled live from the Pause Menu.
- **Classic inventory (`game_tick.cpp`):** Pressing `Inventory / Next Weapon` (`Enter`) equips the best carried weapon when unarmed and otherwise cycles through all carried weapons and fists; Modern `1..4`, `` ` ``, `MMB`, and mouse wheel weapon controls are disabled.
- **Authentic 1999 vehicles (`input_actions.cpp`, `vehicle.cpp`):** Sets `veh->IsAnalog = 0` with digital steering (`-1` / `0` / `+1`), `Forward | Punch → VEH_ACCEL`, `Backward | Kick → VEH_DECEL`, `VEH_FASTER`, sticky `Jump → VEH_SIREN` (draining pending Jump presses on foot), and `Action` to exit. `vehicle.cpp::pedals()` restores the retail 1999 combined brake-to-reverse pedal (hard brake moving forward, immediate transition to `Dir = -2` at `velocity <= 200` with no 0.5 s `RevLatch`/`GasLatch` pause), and `draw_car` lights reverse lamps when reversing via `VEH_DECEL`.
- **Seamless gamepad hot-switch:** Gamepads never enter Classic mode. Any gamepad stick/button/trigger input switches `active_input_device` to `XBOX` or `DUALSENSE`, making `KEYBINDS_is_classic_kbm_active()` return `false` immediately so gamepad play runs full modern analog movement, camera, combat, inventory, and vehicle controls.

## Settings Key Bindings & About UI

Both sub-views live in `new_game/src/settings/settings_ui.cpp` and are shared between the Main Menu (`Options`) and the Pause Menu (`Settings`):

- **`Settings → Controls → Key Bindings...`:**
  - Header shows the active scheme (`Modern` or `Classic (1999)`).
  - Scrollable 3-column layout: **Action** | **Key / Mouse** (clickable/editable pill) | **Gamepad** (read-only Xbox or PlayStation icon).
  - Gamepad glyphs render at full opacity (`INPUT_GLYPH_ALPHA_OPAQUE = 0xFF`) from the embedded Kenney atlases (`glyphs_generic.png` / `glyphs_ps.png`) via `input_glyph_draw_by_id()`, automatically picking PlayStation icons when a DualSense controller is active or connected (`input_glyph_active_gamepad_device()`) and rendering 2-icon chords (`D-Pad Up + Right`) for Grenade.
  - Footer strip shows per-action hints (plus a reminder in Classic mode that gamepads still use Modern analog controls).
  - **Capture safety:** `SETTINGS_is_capturing_input()` suppresses `gamemenu.cpp`'s Pause-cancel interception and `settings_ui.cpp`'s confirm pre-consume while waiting for a key or mouse button, and drains held inputs on bind or `Esc` cancel so nothing leaks into the menu or gameplay.
- **`Settings → Game → About...`:**
  - Displays `ABOUT`, `OpenChaos v<OPENCHAOS_VERSION>`, and a short project intro routed through `LOC_own()`.
  - Lists 3 selectable project links (**GitHub** `github.com/GamesDevProjects`, **Boosty** `boosty.to/gamesdev`, **YouTube** `youtube.com/@ggamesdev`) followed by a `"Based on:"` attribution section with 2 selectable source repository links (**OpenChaos (UltimaBeaR)** `github.com/UltimaBeaR/OpenChaos` and **Original Source (Mike Diskett)** `github.com/dizzy2003/MuckyFoot-UrbanChaos`).
  - Pressing Confirm on any row opens the URL in the system browser via `sdl3_open_url()` (`SDL_OpenURL()`).

## JSON persistence (`OpenChaos.config.json`)

Bindings and the active control scheme persist in three sections of `OpenChaos.config.json` (initialized in `oc_config.cpp` and loaded/saved immediately by `keybinds_core.cpp`):

```json
{
  "controls": {
    "scheme": "modern"
  },
  "keybinds_modern": {
    "foot_move_forward": "KKEY_W",
    "foot_punch": "MBTN_LEFT",
    "car_steer_left": "KKEY_A"
  },
  "keybinds_classic": {
    "move_forward": "KKEY_UP",
    "punch": "KKEY_Z",
    "cam_view_1": "KKEY_F5"
  }
}
```

Unrecognized tokens, mouse buttons in `keybinds_classic`, or reserved keys (`KKEY_ESCAPE`, `KKEY_F1`) log a warning to `stderr` and fall back cleanly to their default binding.

## Architecture & localization

- **Core module:** `new_game/src/keybinds/keybinds.h` and `new_game/src/keybinds/keybinds_core.cpp` own the action catalogs, default tables, JSON serialization, context-scoped swap logic, compact `FONT2D` key labels, and `input_frame` query wrappers (`KEYBINDS_modern_*`, `KEYBINDS_classic_*`, `KEYBINDS_release_all_gameplay()`). Legacy gameplay `ACT_FOOT_*_KKEY/MBTN` and `ACT_CAR_*_KKEY` constants in `act_foot.h` / `act_car.h` remain only as Modern default reference constants.
- **Engine touch-points:** `sdl3_bridge.cpp` / `input_frame.{h,cpp}` / `input_codes.h` (Mouse 4/5, ISO `<>|`, `sdl3_open_url`), `oc_config.cpp` (config sections), `input_actions.cpp` & `vehicle.cpp` & `game_tick.cpp` & `camera_mode.cpp` & `mouse_capture.cpp` & `elev.cpp` (live gameplay routing), `settings_ui.cpp` & `gamemenu.cpp` & `input_glyphs.{h,cpp}` (UI & glyph rendering).
- **Localization:** Every user-facing string in `keybinds_core.cpp` and `settings_ui.cpp` is a static literal routed through `LOC_own()` and automatically extracted by `tools/localization_testmod/make_testmod.py`.
