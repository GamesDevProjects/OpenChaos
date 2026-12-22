#ifndef GAME_ACTION_MAP_ACT_CAR_H
#define GAME_ACTION_MAP_ACT_CAR_H

// =============================================================================
// ACT_CAR_* — action constants for gameplay in a vehicle: accelerate, brake,
// steering, siren, plus the F9 dev-console hotkey (alongside the foot one in
// act_foot.h — same scancode, two contexts).
//
// ESC → open pause menu lives in act_menu.h (ACT_MENU_TOGGLE_PAUSE_*) — same
// key in both foot and car, owned by menu context.
//
// Gamepad steering reads the virtual movement-intent X axis via
// input_virtual_axis(input, ACT_CAR_STEER_VAXIS) in apply_button_input_car —
// see ACT_CAR_STEER_VAXIS below. Gamepad accelerate / brake / reverse are read
// directly from their GBTN / GTRIG constants below, while KBM vehicle bindings
// (including decoupled steering) are owned by src/keybinds/keybinds_core.cpp.
//
// Naming rules, prefix table, suffix table → see
//   archive/new_game_devlog/input_system/action_map/rules.md
// Step plan (this header is populated in step 3c.6) → see
//   archive/new_game_devlog/input_system/action_map/plan.md
//
// NOTE (rebindable KBM controls): live KBM vehicle bindings — Modern
// (KB_MOD_CAR_*, including decoupled KBM car steering independent from on-foot
// movement) and Classic 1999 (KB_CLS_*) — are now owned by
//   new_game/src/keybinds/keybinds_core.cpp.
// The rebindable ACT_CAR_*_KKEY constants below (ACCEL, BRAKE, REVERSE, SIREN)
// are kept as Modern default reference constants only — changing them does not
// change live gameplay bindings. ACT_CAR_OPEN_DEV_CONSOLE_KKEY (fixed F9) and
// all gamepad/virtual-axis constants (*_GBTN, *_GTRIG, *_VAXIS) remain live.
//
// Device codes used as values (KKEY_*, GBTN_*, ...) live in
//   new_game/src/game/action_map/input_codes.h
// =============================================================================

#include "game/action_map/input_codes.h"

// ---- Accelerate / brake / reverse ------------------------------------------
// Three independent in-car controls (OpenChaos scheme — the original coupled
// brake and reverse onto one button):
//   Gas     — keyboard W     / gamepad R2 (RT)
//   Brake   — keyboard Space / gamepad L1 (LB)   — hard-brake, never reverses
//   Reverse — keyboard S     / gamepad L2 (LT)   — drive backwards
//
// Gamepad pedals (R2/L1/L2) are read directly via input_btn_held /
// input_trigger_raw using the GBTN / GTRIG constants below; KBM pedals are
// read via KEYBINDS_* from src/keybinds/keybinds_core.cpp (separate from the
// WASD movement axis so gas and reverse never cancel each other).
//
// Priority (resolved in vehicle.cpp::pedals): brake > reverse > gas.

constexpr int ACT_CAR_ACCEL_GBTN = GBTN_R2_DIGITAL; // DS: R2, Xbox: RT (digital bit)
constexpr int ACT_CAR_BRAKE_GBTN = GBTN_L1; // DS: L1, Xbox: LB (digital bumper)
constexpr int ACT_CAR_REVERSE_GBTN = GBTN_L2_DIGITAL; // DS: L2, Xbox: LT (digital bit)

// Analog trigger axis — drives proportional acceleration (gas) scaling in
// vehicle.cpp::pedals. Read via input_trigger_raw(...) (0..255). Brake (L1
// bumper) has no analog axis; reverse drives at a fixed rate (no analog).
constexpr int ACT_CAR_ACCEL_GTRIG = GTRIG_R2;

// Default Modern vehicle pedal keys (live KBM bindings — both Modern and
// Classic 1999 — are owned by src/keybinds/keybinds_core.cpp and queried via
// KEYBINDS_* in apply_button_input_car).
constexpr int ACT_CAR_ACCEL_KKEY = KKEY_W; // gas
constexpr int ACT_CAR_BRAKE_KKEY = KKEY_SPACE; // brake
constexpr int ACT_CAR_REVERSE_KKEY = KKEY_S; // reverse

// ---- Siren toggle ----------------------------------------------------------
// Toggles siren / lights in apply_button_input_car. Edge-triggered via
// input_frame's sticky press_pending (level signals would re-fire every
// physics tick while held). Live KBM binding is owned by
// src/keybinds/keybinds_core.cpp (KB_MOD_CAR_SIREN / KB_CLS_JUMP); gamepad
// Triangle (Y) reads ACT_CAR_SIREN_GBTN directly. Triangle is no longer the
// menu-cancel button (moved to Circle) but the drain logic in
// process_hardware_level_input_for_player still drains its press_pending while
// not driving so an on-foot Triangle press doesn't leak into the first
// car-entry tick.

// Default Modern key (live binding owned by src/keybinds/keybinds_core.cpp).
constexpr int ACT_CAR_SIREN_KKEY = KKEY_E;
constexpr int ACT_CAR_SIREN_GBTN = GBTN_NORTH; // DS: Triangle, Xbox: Y

// ---- Steering (virtual movement-intent X axis) -----------------------------
// Gamepad car steering reads the horizontal component of the unified
// movement-intent vector via input_virtual_axis(input, ACT_CAR_STEER_VAXIS) in
// steering_wheel / apply_button_input_car. KBM car steering is decoupled from
// on-foot movement and read via KEYBINDS_modern_held(KB_MOD_CAR_STEER_LEFT /
// RIGHT) in Modern mode, or KEYBINDS_classic_held(KB_CLS_TURN_LEFT / RIGHT) in
// Classic mode. See VAXIS_* in input_codes.h.

constexpr int ACT_CAR_STEER_VAXIS = VAXIS_X;

// ---- Open dev console (gameplay-level hotkey) ------------------------------
// F9 opens the dev console from gameplay. Same scancode as
// ACT_FOOT_OPEN_DEV_CONSOLE_KKEY — separate constant per rules.md (different
// contexts). The actual call site in game_tick.cpp reads both constants.

constexpr int ACT_CAR_OPEN_DEV_CONSOLE_KKEY = KKEY_F9;

#endif // GAME_ACTION_MAP_ACT_CAR_H
