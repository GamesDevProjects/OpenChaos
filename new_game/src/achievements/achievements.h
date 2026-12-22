#ifndef ACHIEVEMENTS_ACHIEVEMENTS_H
#define ACHIEVEMENTS_ACHIEVEMENTS_H

// Native in-game Achievements system (OpenChaos addition, gated behind
// g_feature_flags.ext_achievements).
//
// Thin public C-style API for engine hooks, lifecycle, frontend/pause UI,
// bottom-right unlock toast, and embedded icon/audio asset upload.
// Every function is a safe no-op when g_feature_flags.ext_achievements is false.

#include "engine/core/types.h"
#include <cstddef>

struct Thing;

// ---- Lifecycle -------------------------------------------------------------

// Initialize backend (local JSON, and Steamworks when built with OPENCHAOS_WITH_STEAM).
// Call once during startup after USERDATA and feature flags are ready.
void ACHIEVEMENTS_init(void);

// Flush pending writes and shut down backend/audio resources.
void ACHIEVEMENTS_shutdown(void);

// Periodic tick (Steam callbacks, debounced flush, toast animation timer).
// Safe to call every frame from frontend and gameplay loops.
void ACHIEVEMENTS_tick(void);

// Upload the embedded 1024x1024 RGBA icon atlas to TEXTURE_page_achievements.
// Called whenever GPU textures are built/rebuilt (alongside input_glyphs_init).
void ACHIEVEMENTS_on_textures_ready(void);

// ---- Mission / Quicksave / Cheat Lifecycle ---------------------------------

// Called at the start of every mission load (before QUICKSAVE_apply_pending).
// Resets per-mission runtime flags, detects vanilla vs Extra Mission scope,
// and records the current mission leaf (e.g. "police1").
void ACHIEVEMENTS_on_mission_start(const char* level_path);

// Called when a mission ends (won == true on GS_LEVEL_WON, false on loss/abort).
void ACHIEVEMENTS_on_mission_end(bool won);

// Called when any cheat, debug key, console cheat, frontend skip, or camera
// editor feature is activated. Taints the current mission run until the next
// clean mission start.
void ACHIEVEMENTS_mark_cheated(void);

// True if cheats/debug keys have tainted the current mission run.
bool ACHIEVEMENTS_is_cheated(void);

// Called right after a quicksave file is written cleanly. Writes companion
// sidecar `<quicksave_path>.ach.json` with current session flags and a
// timestamp/size fingerprint of the quicksave file.
void ACHIEVEMENTS_on_quicksave_save(const char* quicksave_path);

// Called right after a quicksave file is restored cleanly. Restores session
// flags from `<quicksave_path>.ach.json`; if the sidecar is missing or does
// not match the quicksave file, marks the run tainted.
void ACHIEVEMENTS_on_quicksave_load(const char* quicksave_path);

// ---- Gameplay & Mission Hooks (1-line call sites) --------------------------

// Called when an EWAY waypoint becomes active (`ew->id` is the .ucm designer ID).
void ACHIEVEMENTS_on_waypoint_active(SLONG ew_id);

// Called when a SPECIAL_TREASURE item is picked up by the player (`ew_id` is
// the designer ID resolved from EWAY_way[special->waypoint].id).
void ACHIEVEMENTS_on_treasure_pickup(SLONG ew_id);

// Called when `p_person` is arrested by `p_arrester` (hook checks NET_PERSON(0)).
void ACHIEVEMENTS_on_person_arrested(Thing* p_arrester, Thing* p_victim);

// Called when a hostile/NPC is knocked out or killed by `p_attacker`.
// Checks car-surfing takedown, can-distraction stealth KO, and Semtex rescue.
void ACHIEVEMENTS_on_person_neutralized(Thing* p_attacker, Thing* p_victim, bool killed, bool stealth_whip);

// Called when a thrown can (`DIRT_TYPE_THROWCAN`) is shot mid-air by `p_shooter`,
// or when it bounces on the ground (`hit_by_gun == false`).
void ACHIEVEMENTS_on_can_event(SLONG dirt_index, Thing* p_shooter, bool hit_by_gun);

// Called when an enemy enters `PCOM_AI_STATE_INVESTIGATING` due to a thrown can.
void ACHIEVEMENTS_on_can_distract(Thing* p_enemy);

// Called when `drop_on_heads` lands `p_attacker` on `p_victim` with velocity `dy`.
void ACHIEVEMENTS_on_drop_on_head(Thing* p_attacker, Thing* p_victim, SLONG dy);

// Called when `p_attacker` sweeps `p_victim` with `sweep_feet`.
// `from_block_counter`: true for block->leg-sweep counter.
// `from_slide`: true for running skid-stop slide tackle.
void ACHIEVEMENTS_on_leg_sweep(Thing* p_attacker, Thing* p_victim, bool from_block_counter, bool from_slide);

// Called when player stops running skid-stop slide (resets current slide tally).
void ACHIEVEMENTS_on_slide_end(void);

// Called when `p_attacker` disarms `p_victim` in melee (`drop_current_gun`).
void ACHIEVEMENTS_on_melee_disarm(Thing* p_attacker, Thing* p_victim);

// Called after `damage_person_on_land` applies landing damage to `p_person`.
void ACHIEVEMENTS_on_hard_landing(Thing* p_person, SLONG dy, bool survived);

// Scoped context around lamppost shockwave in ob.cpp (`OB_damage`).
void ACHIEVEMENTS_set_lamppost_context(bool active, Thing* p_aggressor);

// Called inside `create_shockwave` when `p_victim` (CLASS_PERSON) takes shockwave hit.
void ACHIEVEMENTS_on_shockwave_hit(Thing* p_aggressor, Thing* p_victim, SLONG hitpoints);

// Called when player clears a live mine or laser tripwire without detonating it.
void ACHIEVEMENTS_on_hazard_jumped(void);

// Called when `EWAY_DO_MAKE_PERSON_PEE` sets `FLAG_PERSON_PEEING` on `p_person`.
void ACHIEVEMENTS_on_person_peed(Thing* p_person);

// Called when a stationary traffic cone (`BARREL_TYPE_CONE`) is knocked over.
void ACHIEVEMENTS_on_cone_hit(void);

// Called when player cooks off a grenade in their own hand (`special.cpp`).
void ACHIEVEMENTS_on_grenade_hand_explosion(Thing* p_person);

// Called when `p_person` sits down on a park bench (`set_person_sit_down`).
void ACHIEVEMENTS_on_bench_sit(Thing* p_person);

// Called when `p_attacker` lands an unblocked flying kick on `p_victim`.
void ACHIEVEMENTS_on_flying_kick_hit(Thing* p_attacker, Thing* p_victim);

// ---- Frontend (Main Menu) UI -----------------------------------------------

// Inserts the "Achievements" button into FE_MAINMENU right after "Extra Mission".
void ACHIEVEMENTS_main_menu_add(void);

// Called from FRONTEND_mode() when entering FE_ACHIEVEMENTS.
void ACHIEVEMENTS_on_frontend_mode(SBYTE mode, bool bDoTransition);

// Called from FRONTEND_display_overlay() when menu_state.mode == FE_ACHIEVEMENTS.
void ACHIEVEMENTS_frontend_display_overlay(void);

// Called from FRONTEND_input() when menu_state.mode == FE_ACHIEVEMENTS.
bool ACHIEVEMENTS_frontend_handle_input(SLONG input, UBYTE any_button, UBYTE* out_res);

// ---- Pause Menu UI ---------------------------------------------------------

// Sentinel XLAT ID stored in GAMEMENU_Menu::word[] for the Pause menu row.
// Outside the valid X_* range (xlat_str.h currently uses 0..~240).
constexpr UBYTE ACHIEVEMENTS_PAUSE_WORD_SENTINEL = 250;

// Inserts "Achievements" into the Pause menu row array (when flag is on).
void ACHIEVEMENTS_pause_menu_hook(UBYTE* row);

// Opens the Achievements browser from the Pause menu (defaults to This Mission
// tab when the current mission has campaign achievements).
void ACHIEVEMENTS_pause_open(void);

// Processes navigation while GAMEMENU_menu_type == GAMEMENU_MENU_TYPE_ACHIEVEMENTS.
// Returns true when the user closes the browser back to the Pause menu.
bool ACHIEVEMENTS_pause_process(void);

// Draws the Achievements browser overlay inside GAMEMENU_draw().
void ACHIEVEMENTS_pause_draw(void);

// ---- Bottom-Right Unlock Toast ---------------------------------------------

// Draws the active unlock toast (bottom-right, Steam-style) inside
// ui_render_post_composition(), right before crt_effect_apply().
void ACHIEVEMENTS_draw_toast(void);

#endif // ACHIEVEMENTS_ACHIEVEMENTS_H
