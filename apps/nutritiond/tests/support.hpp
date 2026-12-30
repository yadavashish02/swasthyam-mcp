#pragma once

#include "harness.hpp"
#include "swasthyam/swasthyam.hpp"

#include <string>

using namespace swasthyam;

// 2026-03-15 12:00:00 IST = 2026-03-15 06:30:00 UTC
inline constexpr InstantMs kNoonIstMs = 1773556200000LL;

inline Nutrients macros(double kcal, double p, double c, double f) {
    Nutrients n;
    n.calories = kcal;
    n.protein_g = p;
    n.carbs_g = c;
    n.fat_g = f;
    return n;
}

inline MealItemInput item(std::string name, double kcal, double p, double c, double f) {
    MealItemInput in;
    in.name = std::move(name);
    in.nutrients = macros(kcal, p, c, f);
    return in;
}

inline CatalogFood food(std::string id, FoodSource source, std::string name,
                        std::vector<std::string> aliases, Nutrients per_100g) {
    CatalogFood f;
    f.id = std::move(id);
    f.source = source;
    f.source_id = f.id;
    f.name = std::move(name);
    f.aliases = std::move(aliases);
    f.per_100g = per_100g;
    return f;
}

inline LogMealRequest meal_req(std::string description, Nutrients totals) {
    LogMealRequest req;
    req.description = std::move(description);
    req.totals = totals;
    req.meal_type = MealType::lunch;
    return req;
}

inline Engine make_engine(FrozenClock& clock) {
    auto engine = Engine::in_memory(clock);
    REQUIRE_OK(engine.ensure_profile("user-a"));
    REQUIRE_OK(engine.ensure_profile("user-b"));
    return engine;
}
