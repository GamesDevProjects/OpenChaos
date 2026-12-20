#ifndef ACHIEVEMENTS_INTERNAL_H
#define ACHIEVEMENTS_INTERNAL_H

#include "achievements/achievements_backend.h"
#include "achievements/achievements_catalog.h"
#include <cstdint>

// Internal glue between achievements_tracker.cpp, achievements_ui.cpp,
// and achievements_assets.cpp.

// Current mission lowercase .ucm stem (e.g. "police1"), or "" in frontend.
const char* ACHIEVEMENTS_current_mission_leaf(void);

// True if current mission is a vanilla campaign mission (not Extra Missions).
bool ACHIEVEMENTS_current_is_vanilla_campaign(void);

// Enqueue bottom-right unlock toast + chime for catalog index `idx`.
void ACHIEVEMENTS_enqueue_toast(int catalog_idx);

// Initialize / shut down / play the embedded unlock chime WAV on a dedicated
// non-speech audio path (never interrupts voice channel 0).
void ACHIEVEMENTS_assets_init(void);
void ACHIEVEMENTS_assets_shutdown(void);
void ACHIEVEMENTS_play_unlock_chime(void);

// Single 1024x1024 RGBA atlas grid geometry (16x16 grid of 64x64 icons):
//   Slots 0..38  (rows 0..2): unlocked PS Magazine color icons
//   Slots 48..86 (rows 3..5): locked Field Manual B&W icons
constexpr int ACHIEVEMENTS_ATLAS_PX = 1024;
constexpr int ACHIEVEMENTS_ATLAS_CELL_PX = 64;
constexpr int ACHIEVEMENTS_ATLAS_COLS = ACHIEVEMENTS_ATLAS_PX / ACHIEVEMENTS_ATLAS_CELL_PX; // 16
constexpr int ACHIEVEMENTS_ATLAS_LOCKED_ROW_OFFSET = 3; // slot = (row_offset * 16) + icon_index

#endif // ACHIEVEMENTS_INTERNAL_H
