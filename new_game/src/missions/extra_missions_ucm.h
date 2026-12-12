#ifndef MISSIONS_EXTRA_MISSIONS_UCM_H
#define MISSIONS_EXTRA_MISSIONS_UCM_H

// Read-only, bounds-checked .ucm binary inspector + disk asset/voice probe
// with session cache. Never mutates engine state and never asserts on
// truncated, stub, legacy (v0-v7), or malformed files.

#include "engine/core/types.h"

#include <cstdint>
#include <string>
#include <vector>

enum class UcmAssetStatus : uint8_t {
    None = 0, // path is empty in .ucm header
    Ok, // file found on disk (pack overlay or vanilla)
    Missing // path specified in header but not found on disk
};

struct UcmMetadata {
    // File-level info
    bool file_exists = false;
    std::string resolved_path;
    uint64_t file_size = 0;
    SLONG version = 0;
    SLONG flags = 0; // MISSION_FLAG_*

    // Header paths & disk existence
    std::string brief_name;
    std::string lightmap_name;
    UcmAssetStatus lightmap_status = UcmAssetStatus::None;
    std::string map_name;
    UcmAssetStatus map_status = UcmAssetStatus::None;
    std::string mission_name;
    std::string citsez_name;
    UcmAssetStatus citsez_status = UcmAssetStatus::None;

    // Header scalars
    UBYTE crime_rate = 50;
    UBYTE fake_civs = 0;
    UBYTE boredom_rate = 4;
    UBYTE fake_cars = 0;
    UBYTE music_world = 1;
    bool has_v9_fields = false;

    // Optional lighting metadata read safely from .lgt (when available)
    bool has_lgt_info = false;
    bool is_daytime = false;
    bool lamposts_on = false;

    // EventPoint breakdown
    int used_waypoints = 0;
    int player_spawn_count = 0;
    std::vector<std::string> player_types; // e.g. "Darci", "Roper", "Cop", "Thug"
    int hostile_count = 0;
    int friendly_civ_count = 0;
    int vehicle_count = 0;
    int item_count = 0;
    int camera_count = 0;
    int conversation_count = 0;
    int bonus_count = 0;
    int creature_count = 0;

    bool has_balrog = false;
    bool has_bane = false;
    bool has_gargoyle = false;
    bool has_bat = false;

    bool has_win_trigger = false;
    bool has_fail_trigger = false;

    // Post-EventPoint messages & cutscenes
    int message_count = 0;
    int cutscene_count = 0;
    std::vector<std::string> opening_messages; // up to 3 non-empty sanitized messages

    // Voice files on disk
    int voice_wav_count = 0;
    bool briefing_voice_specified = false;
    bool briefing_voice_exists = false;

    // Health / risk flags
    bool is_stub = false;
    bool missing_map = false;
    bool no_player_spawn = false;
    bool is_multiplayer = false;
    bool no_win_condition = false;
    bool is_legacy_format = false;
    bool can_launch = false;
};

// Inspects a .ucm file (resolving through `pack_dir_utf8` first, then vanilla
// roots) and returns a cached reference to its extracted metadata.
// Safe to call repeatedly per frame; results are cached for the session keyed
// by (pack_dir_utf8, ucm_rel_path, briefing_voice_rel_path).
const UcmMetadata& EXTRA_MISSIONS_inspect_ucm(
    const std::string& pack_dir_utf8,
    const std::string& ucm_rel_path,
    const std::string& briefing_voice_rel_path);

// Clears the session inspection cache (e.g. when packs are rescanned).
void EXTRA_MISSIONS_clear_ucm_cache(void);

#endif // MISSIONS_EXTRA_MISSIONS_UCM_H
