#ifndef ACHIEVEMENTS_CATALOG_H
#define ACHIEVEMENTS_CATALOG_H

#include "engine/core/types.h"
#include <cstddef>
#include <cstdint>

enum class AchievementCategory : uint8_t {
    General = 0,
    Missions = 1
};

// Static definition of one achievement. All English strings are static literals
// so LOC_own() can safely cache translations by pointer address.
struct AchievementDef {
    const char* api_name;        // Stable ASCII key (local JSON + Steamworks ID)
    AchievementCategory category;
    const char* mission_leaf;    // Lowercase .ucm stem (e.g. "police1"), pipe-separated list
                                 // (e.g. "testdrive1a|testdrive2|testdrive3"), or nullptr for any
    const char* mission_label;   // Human-readable fallback tag or nullptr (resolved via campaign data)
    const char* title_en;        // Static English title literal (passed to LOC_own)
    const char* hint_en;         // Static English hint literal (passed to LOC_own)
    int32_t progress_max;        // 1 for binary achievements, >1 for multi-part (bitmask)
    bool campaign_only;          // True for vanilla campaign missions (!EXTRA_MISSIONS_is_active())
    uint16_t icon_index;         // Slot 0..40 inside achievements_atlas.png
};

constexpr size_t ACHIEVEMENT_COUNT = 41;

// Returns pointer to the static catalog table of ACHIEVEMENT_COUNT definitions.
const AchievementDef* ACHIEVEMENTS_catalog(void);

// Lookup index by stable api_name, or -1 if not found.
int ACHIEVEMENTS_find_index(const char* api_name);

// True if `def` applies to the given lowercase mission stem (e.g. "police1").
bool ACHIEVEMENTS_matches_mission(const AchievementDef& def, const char* mission_leaf);

#endif // ACHIEVEMENTS_CATALOG_H
