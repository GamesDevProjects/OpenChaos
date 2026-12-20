#ifndef ACHIEVEMENTS_BACKEND_H
#define ACHIEVEMENTS_BACKEND_H

#include <cstdint>

struct AchievementRecord {
    bool unlocked = false;
    int64_t unlocked_unix = 0; // UTC epoch seconds (0 if locked)
    int32_t progress = 0;      // Current count (popcount(mask) for bitmask achievements)
    uint32_t mask = 0;         // Bitmask of distinct completed sub-objectives
};

// Abstract backend so LocalJsonBackend can be paired with SteamBackend
// (ISteamUserStats) without touching gameplay hooks or UI.
class IAchievementBackend {
public:
    virtual ~IAchievementBackend() = default;
    virtual bool init() = 0;
    virtual void shutdown() = 0;
    virtual void tick() = 0;
    virtual bool is_unlocked(const char* api_name) const = 0;
    virtual AchievementRecord get_record(const char* api_name) const = 0;
    // Sets bit `bit` (0..31), updates progress = popcount(mask), and unlocks
    // when progress >= target_count. Returns true iff this call transitioned
    // the achievement from locked -> unlocked.
    virtual bool set_bit(const char* api_name, uint32_t bit, int32_t target_count) = 0;
    // Sets linear progress and unlocks when value >= max_value. Returns true
    // iff this call transitioned locked -> unlocked.
    virtual bool set_progress(const char* api_name, int32_t value, int32_t max_value) = 0;
    // Unlocks immediately. Returns true iff this call transitioned locked -> unlocked.
    virtual bool unlock(const char* api_name) = 0;
    virtual void flush() = 0;
};

// Factory functions for the local JSON backend and compile-time-optional Steamworks backend.
IAchievementBackend* ACHIEVEMENTS_create_local_backend(void);
IAchievementBackend* ACHIEVEMENTS_create_steam_backend(IAchievementBackend* local_fallback);

// Shared backend accessor for UI & tracker.
IAchievementBackend* ACHIEVEMENTS_backend(void);

#endif // ACHIEVEMENTS_BACKEND_H
