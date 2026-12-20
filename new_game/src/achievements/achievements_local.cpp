#include "achievements/achievements_backend.h"
#include "achievements/achievements_catalog.h"

#include "engine/io/user_data.h"

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>

namespace {

constexpr int ACHIEVEMENTS_JSON_SCHEMA_VERSION = 1;
constexpr const char* ACHIEVEMENTS_FILENAME = "achievements.json";
constexpr const char* ACHIEVEMENTS_TMP_FILENAME = "achievements.json.tmp";

std::filesystem::path utf8_fs_path(const std::string& s)
{
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

int32_t popcount32(uint32_t x)
{
    int32_t count = 0;
    while (x) {
        x &= (x - 1u);
        ++count;
    }
    return count;
}

class LocalJsonBackend final : public IAchievementBackend {
public:
    bool init() override
    {
        char buf[512] = {};
        if (!USERDATA_resolve_write(ACHIEVEMENTS_FILENAME, buf, sizeof(buf))) {
            return false;
        }
        m_path = buf;

        char tmp_buf[512] = {};
        if (USERDATA_resolve_write(ACHIEVEMENTS_TMP_FILENAME, tmp_buf, sizeof(tmp_buf))) {
            m_tmp_path = tmp_buf;
        } else {
            m_tmp_path = m_path + ".tmp";
        }

        load_from_disk();
        m_dirty = false;
        return true;
    }

    void shutdown() override
    {
        flush();
    }

    void tick() override
    {
        if (m_dirty) {
            flush();
        }
    }

    bool is_unlocked(const char* api_name) const override
    {
        if (!api_name)
            return false;
        auto it = m_records.find(api_name);
        return it != m_records.end() && it->second.unlocked;
    }

    AchievementRecord get_record(const char* api_name) const override
    {
        if (!api_name)
            return {};
        auto it = m_records.find(api_name);
        if (it == m_records.end())
            return {};
        return it->second;
    }

    bool set_bit(const char* api_name, uint32_t bit, int32_t target_count) override
    {
        if (!api_name || bit >= 32u || target_count <= 0)
            return false;
        AchievementRecord& rec = m_records[api_name];
        const uint32_t bit_mask = (1u << bit);
        if ((rec.mask & bit_mask) == 0u) {
            rec.mask |= bit_mask;
            rec.progress = popcount32(rec.mask);
            if (rec.progress > target_count)
                rec.progress = target_count;
            m_dirty = true;
        }
        if (!rec.unlocked && rec.progress >= target_count) {
            rec.unlocked = true;
            rec.unlocked_unix = static_cast<int64_t>(std::time(nullptr));
            rec.progress = target_count;
            m_dirty = true;
            flush();
            return true;
        }
        if (m_dirty) {
            flush();
        }
        return false;
    }

    bool set_progress(const char* api_name, int32_t value, int32_t max_value) override
    {
        if (!api_name || max_value <= 0)
            return false;
        AchievementRecord& rec = m_records[api_name];
        if (value > max_value)
            value = max_value;
        if (value > rec.progress) {
            rec.progress = value;
            m_dirty = true;
        }
        if (!rec.unlocked && rec.progress >= max_value) {
            rec.unlocked = true;
            rec.unlocked_unix = static_cast<int64_t>(std::time(nullptr));
            rec.progress = max_value;
            m_dirty = true;
            flush();
            return true;
        }
        if (m_dirty) {
            flush();
        }
        return false;
    }

    bool unlock(const char* api_name) override
    {
        if (!api_name)
            return false;
        AchievementRecord& rec = m_records[api_name];
        if (rec.unlocked)
            return false;
        const int idx = ACHIEVEMENTS_find_index(api_name);
        const int32_t target = (idx >= 0) ? ACHIEVEMENTS_catalog()[idx].progress_max : 1;
        rec.unlocked = true;
        rec.unlocked_unix = static_cast<int64_t>(std::time(nullptr));
        if (rec.progress < target)
            rec.progress = target;
        if (target == 1 && rec.mask == 0u)
            rec.mask = 1u;
        m_dirty = true;
        flush();
        return true;
    }

    void flush() override
    {
        if (!m_dirty || m_path.empty())
            return;

        nlohmann::json root;
        root["schema_version"] = ACHIEVEMENTS_JSON_SCHEMA_VERSION;
        nlohmann::json map = nlohmann::json::object();

        const AchievementDef* catalog = ACHIEVEMENTS_catalog();
        for (size_t i = 0; i < ACHIEVEMENT_COUNT; ++i) {
            auto it = m_records.find(catalog[i].api_name);
            if (it == m_records.end())
                continue;
            const AchievementRecord& rec = it->second;
            if (!rec.unlocked && rec.progress == 0 && rec.mask == 0u)
                continue;
            map[catalog[i].api_name] = {
                { "unlocked", rec.unlocked },
                { "unlocked_unix", rec.unlocked_unix },
                { "progress", rec.progress },
                { "mask", rec.mask }
            };
        }
        root["achievements"] = std::move(map);

        try {
            std::ofstream out(utf8_fs_path(m_tmp_path), std::ios::binary | std::ios::trunc);
            if (!out)
                return;
            const std::string text = root.dump(2);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            out.close();
            if (!out)
                return;

            std::error_code ec;
            std::filesystem::rename(
                utf8_fs_path(m_tmp_path),
                utf8_fs_path(m_path),
                ec);
            if (ec) {
                std::filesystem::remove(utf8_fs_path(m_path), ec);
                ec.clear();
                std::filesystem::rename(
                    utf8_fs_path(m_tmp_path),
                    utf8_fs_path(m_path),
                    ec);
            }
            if (!ec) {
                m_dirty = false;
            }
        } catch (...) {
            // Non-fatal: keep in-memory progress intact and retry on next flush.
        }
    }

private:
    void load_from_disk()
    {
        m_records.clear();
        if (m_path.empty())
            return;

        std::ifstream in(utf8_fs_path(m_path), std::ios::binary);
        if (!in)
            return;

        const nlohmann::json root = nlohmann::json::parse(in, nullptr, false);
        if (root.is_discarded() || !root.is_object())
            return;

        const auto ach_it = root.find("achievements");
        if (ach_it == root.end() || !ach_it->is_object())
            return;

        for (auto it = ach_it->begin(); it != ach_it->end(); ++it) {
            if (!it.value().is_object())
                continue;
            if (ACHIEVEMENTS_find_index(it.key().c_str()) < 0)
                continue;
            AchievementRecord rec;
            rec.unlocked = it.value().value("unlocked", false);
            rec.unlocked_unix = it.value().value("unlocked_unix", int64_t(0));
            rec.progress = it.value().value("progress", int32_t(0));
            rec.mask = it.value().value("mask", uint32_t(0));
            if (rec.mask != 0u) {
                const int32_t pop = popcount32(rec.mask);
                if (pop > rec.progress)
                    rec.progress = pop;
            }
            m_records[it.key()] = rec;
        }
    }

    std::string m_path;
    std::string m_tmp_path;
    std::unordered_map<std::string, AchievementRecord> m_records;
    bool m_dirty = false;
};

} // namespace

IAchievementBackend* ACHIEVEMENTS_create_local_backend(void)
{
    return new LocalJsonBackend();
}
