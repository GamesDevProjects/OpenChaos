#include "achievements/achievements_backend.h"

// Compile-time-optional Steamworks backend skeleton.
// Build with -DOPENCHAOS_WITH_STEAM and link steam_api64 to enable bidirectional
// sync between LocalJsonBackend and ISteamUserStats. When disabled, returns the
// local backend directly with zero Steam SDK dependency.

#ifdef OPENCHAOS_WITH_STEAM
#include <steam/steam_api.h>

namespace {

class SteamCompositeBackend final : public IAchievementBackend {
public:
    explicit SteamCompositeBackend(IAchievementBackend* local)
        : m_local(local)
    {
    }

    bool init() override
    {
        if (m_local)
            m_local->init();
        m_steam_ready = (SteamUserStats() != nullptr) && SteamUserStats()->RequestCurrentStats();
        return true;
    }

    void shutdown() override
    {
        flush();
        if (m_local)
            m_local->shutdown();
    }

    void tick() override
    {
        if (m_local)
            m_local->tick();
        if (m_steam_ready) {
            SteamAPI_RunCallbacks();
            if (m_steam_dirty) {
                SteamUserStats()->StoreStats();
                m_steam_dirty = false;
            }
        }
    }

    bool is_unlocked(const char* api_name) const override
    {
        return m_local ? m_local->is_unlocked(api_name) : false;
    }

    AchievementRecord get_record(const char* api_name) const override
    {
        return m_local ? m_local->get_record(api_name) : AchievementRecord{};
    }

    bool set_bit(const char* api_name, uint32_t bit, int32_t target_count) override
    {
        const bool newly = m_local ? m_local->set_bit(api_name, bit, target_count) : false;
        if (newly)
            push_steam_unlock(api_name);
        return newly;
    }

    bool set_progress(const char* api_name, int32_t value, int32_t max_value) override
    {
        const bool newly = m_local ? m_local->set_progress(api_name, value, max_value) : false;
        if (newly)
            push_steam_unlock(api_name);
        return newly;
    }

    bool unlock(const char* api_name) override
    {
        const bool newly = m_local ? m_local->unlock(api_name) : false;
        if (newly)
            push_steam_unlock(api_name);
        return newly;
    }

    void flush() override
    {
        if (m_local)
            m_local->flush();
        if (m_steam_ready && m_steam_dirty) {
            SteamUserStats()->StoreStats();
            m_steam_dirty = false;
        }
    }

private:
    void push_steam_unlock(const char* api_name)
    {
        if (!m_steam_ready || !api_name || !SteamUserStats())
            return;
        SteamUserStats()->SetAchievement(api_name);
        m_steam_dirty = true;
    }

    IAchievementBackend* m_local = nullptr;
    bool m_steam_ready = false;
    bool m_steam_dirty = false;
};

} // namespace

IAchievementBackend* ACHIEVEMENTS_create_steam_backend(IAchievementBackend* local_fallback)
{
    return new SteamCompositeBackend(local_fallback);
}

#else

IAchievementBackend* ACHIEVEMENTS_create_steam_backend(IAchievementBackend* local_fallback)
{
    return local_fallback;
}

#endif
