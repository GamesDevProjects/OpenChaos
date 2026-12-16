#ifndef MISSIONS_EXTRA_MISSIONS_H
#define MISSIONS_EXTRA_MISSIONS_H

// Extra Missions & Custom Campaign Pack system (OpenChaos addition, feature
// flag g_feature_flags.ext_extra_missions).
//
// Discovers mission packs in mission/<pack_id>/pack.json (user-data root first,
// then install root), provides pack/mission selection and live .ucm metadata
// inspection screens in the frontend, isolates progression and quick saves from
// the vanilla campaign, and overlays pack-local assets (.ucm/.iam/.lgt/.txt/.wav).

#include "engine/core/types.h"
#include <cstddef>

// True while a mission launched from Extra Missions is running (stays true
// across GS_REPLAY restarts and quick loads; cleared on win/loss/abort/failure).
bool EXTRA_MISSIONS_is_active(void);

// True when the currently selected Extra Mission pack is a .sty storyboard
// campaign with valid overworld district map coordinates (so FE_EXTRA_MISSIONS
// uses the native Union City map screen instead of the list screen).
bool EXTRA_MISSIONS_current_pack_uses_map(void);

// Inserts the "Extra Mission" button into FE_MAINMENU at index 3 (right after
// Save Game at index 2 so vanilla AllowSave logic is untouched). No-op when
// g_feature_flags.ext_extra_missions is false.
void EXTRA_MISSIONS_main_menu_add(void);

// Called from FRONTEND_init() on re-entry after a mission ends. If returning
// from an Extra Mission, restores the frontend stack directly onto
// FE_EXTRA_MISSIONS (preserving selected pack and cursor) and returns true.
bool EXTRA_MISSIONS_on_frontend_init(void);

// Called from FRONTEND_mode() when entering FE_EXTRA_PACKS, FE_EXTRA_MISSIONS,
// or FE_EXTRA_BRIEF. Initializes transitions, sets menu_state.title, and
// prepares screen state (including briefing voice on FE_EXTRA_BRIEF).
void EXTRA_MISSIONS_on_mode(SBYTE mode, bool bDoTransition);

// Called from FRONTEND_display_overlay() to render custom FONT2D UI for
// FE_EXTRA_PACKS, FE_EXTRA_MISSIONS, and FE_EXTRA_BRIEF.
void EXTRA_MISSIONS_display_overlay(void);

// Called from FRONTEND_input(). When on an Extra Missions screen, handles all
// keyboard/gamepad navigation, sets *out_res (0 or FE_START), and returns true.
bool EXTRA_MISSIONS_handle_input(SLONG input, UBYTE any_button, UBYTE* out_res);

// Called from FRONTEND_loop() when res == FE_START. If launching from
// FE_EXTRA_BRIEF, snapshots vanilla RAM state, configures level globals, activates
// the extra-mission session, and returns true.
bool EXTRA_MISSIONS_launch_selected(void);

// Called at the top of FRONTEND_level_won(). If an Extra Mission is active,
// persists pack progress/stats (when enabled), restores vanilla RAM state,
// schedules return to FE_EXTRA_MISSIONS, and returns true.
bool EXTRA_MISSIONS_on_level_won(void);

// Called at the top of FRONTEND_level_lost() and on game_init() failure.
// If an Extra Mission is active, restores vanilla RAM state, schedules return
// to FE_EXTRA_MISSIONS, and returns true.
bool EXTRA_MISSIONS_on_level_lost(void);

// Resolves a relative asset path against the active pack's directory (during an
// active Extra Mission or while previewing a mission on FE_EXTRA_BRIEF).
// Rejects absolute paths and ".." traversal; normalizes leading "./" and '\'.
// Returns true and writes the resolved path into `out` if the file exists.
bool EXTRA_MISSIONS_resolve_asset(const char* rel_path, char* out, size_t out_size);

// Builds an isolated quicksave tag "m_<pack_id>_<mission_id>" (sanitized to
// [a-z0-9_-], bounded to out_size - 1) when an Extra Mission is active.
// Returns false when not in an Extra Mission.
bool EXTRA_MISSIONS_quicksave_tag(char* out, size_t out_size);

// Parses CLI direct-launch arguments (--extra-mission <pack>:<mission> or
// --pack <pack> --mission <mission>). Called once from startup.cpp.
void EXTRA_MISSIONS_parse_cli(int argc, char* argv[]);

// True while a CLI direct-launch request is queued (used to skip intro FMVs).
bool EXTRA_MISSIONS_cli_pending(void);

// Consumes any pending CLI direct-launch request on first FRONTEND_loop() entry.
// Returns true if the target mission was validated and launched (caller should
// immediately return STARTS_START).
bool EXTRA_MISSIONS_try_cli_launch(void);

// ---------------------------------------------------------------------------
// Internal shared types/helpers (used only by extra_missions*.cpp)
// ---------------------------------------------------------------------------
#ifdef EXTRA_MISSIONS_INTERNAL

#include <array>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct ExtraMissionStats {
    UBYTE strength = 0;
    UBYTE constitution = 0;
    UBYTE skill = 0;
    UBYTE stamina = 0;
};

struct ExtraDistrict {
    int id = -1; // 0-based index in .sty [districts]
    std::string name; // display text in active font codepage
    int x = 0; // screen coordinate (mapx - 16, matching FRONTEND_districts)
    int y = 0; // screen coordinate (mapy - 32, matching FRONTEND_districts)
};

struct ExtraMissionEntry {
    std::string id;
    std::vector<std::string> parents; // empty = root (always unlocked)
    std::string file; // normalized relative path, e.g. "levels/jung3.ucm"
    std::string title; // display text in active font codepage
    std::string category;
    std::string briefing;
    std::string briefing_voice; // normalized relative path or empty
    std::string notes;
    int district_id = -1; // .sty district index (-1 if unassigned)
    std::optional<bool> has_balrog;
    std::optional<bool> has_bane;
    bool is_semtex = false;
    bool violence = true;
    UBYTE music_mode = 0; // 0=default, 1=fight, 2=assault, 3=drive, 4=finale
};

struct ExtraPackSaveState {
    std::unordered_set<std::string> completed;
    ExtraMissionStats darci;
    ExtraMissionStats roper;
    // Per-mission anti-farm best found deltas: [constitution, strength, stamina, skill].
    std::unordered_map<std::string, std::array<UBYTE, 4>> best_found;
};

struct ExtraMissionPack {
    std::string pack_id;
    std::string dir_utf8; // pack directory path (UTF-8, forward slashes, no trailing slash)
    bool user_folder = false;
    bool is_storyboard = false; // true when loaded from a Darcis Shield / Urban Chaos .sty
    int order = 100;
    std::string title;
    std::string author;
    std::string description;
    bool save_progress = true;
    bool carry_stats = true;
    bool show_metadata = false; // true = show live .ucm inspector on briefing screen (e.g. hidden_missions)
    ExtraMissionStats starting_stats;
    std::vector<ExtraDistrict> districts; // sorted by screen x (matching FRONTEND_districts)
    std::vector<ExtraMissionEntry> missions;
    ExtraPackSaveState save;
};

// Discovery & pack access (implemented in extra_missions.cpp).
void EXTRA_MISSIONS_refresh_packs(void);
const std::vector<ExtraMissionPack>& EXTRA_MISSIONS_get_packs(void);
bool EXTRA_MISSIONS_is_mission_unlocked(const ExtraMissionPack& pack, const ExtraMissionEntry& mission);
bool EXTRA_MISSIONS_is_mission_completed(const ExtraMissionPack& pack, const ExtraMissionEntry& mission);
std::vector<size_t> EXTRA_MISSIONS_unlocked_indices(const ExtraMissionPack& pack);

// UI selection state shared between extra_missions.cpp and extra_missions_ui.cpp.
int EXTRA_MISSIONS_selected_pack_index(void);
void EXTRA_MISSIONS_set_selected_pack_index(int index);
int EXTRA_MISSIONS_selected_mission_cursor(void);
void EXTRA_MISSIONS_set_selected_mission_cursor(int cursor);
const ExtraMissionPack* EXTRA_MISSIONS_current_pack(void);
const ExtraMissionEntry* EXTRA_MISSIONS_current_mission(void);
void EXTRA_MISSIONS_set_preview_pack_dir(const std::string& dir_utf8);
void EXTRA_MISSIONS_clear_preview_pack_dir(void);

// Safe relative path normalization helper (returns false on absolute path or "..").
bool EXTRA_MISSIONS_normalize_rel_path(const char* in, char* out, size_t out_size);

// Convert UTF-8 string to active font single-byte codepage (CP1251 when a
// Cyrillic localization font is loaded, otherwise ASCII-safe fallback).
std::string EXTRA_MISSIONS_utf8_to_display(const std::string& utf8);

#endif // EXTRA_MISSIONS_INTERNAL

#endif // MISSIONS_EXTRA_MISSIONS_H
