#pragma once

#include "swasthyam/engine.hpp"
#include "swasthyam/foods.hpp"
#include "swasthyam/insights.hpp"
#include "swasthyam/sleep.hpp"
#include "swasthyam/weight_trend.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace swasthyam {

struct PgSnapshot {
    std::unordered_map<UserId, Profile> profiles;
    std::unordered_map<UserId, std::vector<Meal>> meals;
    std::unordered_map<UserId, std::vector<SavedMeal>> saved;
    std::unordered_map<UserId, std::vector<PlannedMeal>> planned;
    std::unordered_map<UserId, std::vector<WaterEntry>> water;
    std::unordered_map<UserId, std::vector<WeightEntry>> weight;
    std::unordered_map<UserId, std::vector<BodyEntry>> body;
    std::unordered_map<UserId, std::vector<SleepEntry>> sleep;
    std::unordered_map<UserId, std::vector<ActivityEntry>> activity;
    std::unordered_map<UserId, Goals> goals;
    std::unordered_map<UserId, std::vector<std::pair<std::string, Goals>>> goal_history;
    std::vector<CatalogFood> catalog;
};

class PgStore {
public:
    explicit PgStore(std::string conninfo);
    ~PgStore();

    PgStore(const PgStore&) = delete;
    PgStore& operator=(const PgStore&) = delete;

    std::uint64_t next_id();
    void lock_user(const UserId& user_id);
    void unlock_user(const UserId& user_id);
    void abort_user();
    void load_user(const UserId& user_id, PgSnapshot& snap);
    void save_user(const UserId& user_id, const PgSnapshot& snap);
    void delete_user(const UserId& user_id);
    void load_catalog(std::vector<CatalogFood>& catalog);
    void save_catalog(const std::vector<CatalogFood>& catalog);

private:
    struct Conn;
    struct TxLease;
    std::unique_ptr<Conn> conn_;
    bool session_lock_held_ = false;
    template <typename Fn>
    auto with_reconnect(Fn fn) -> decltype(fn());
};

std::string postgres_conninfo_from_env();
std::string find_migrations_dir();

}  // namespace swasthyam
