#pragma once

#include "swasthyam/portions.hpp"
#include "swasthyam/types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace swasthyam {

struct CatalogFood {
    Id id;
    FoodSource source = FoodSource::usda;
    std::string source_id;
    std::string name;
    std::vector<std::string> aliases;  // English, Hindi, transliteration
    Nutrients per_100g;
    std::vector<FoodPortion> portions;
    std::optional<std::string> barcode;
    std::optional<UserId> owner_id;  // set for user foods
};

struct FoodSearchHit {
    CatalogFood food;
    int rank = 0;
};

// Digits only, 8 to 14 long. Returns empty when invalid.
std::string normalize_barcode(std::string_view raw);

// Ranking for an Indian user:
//   exact alias, then this user's foods, then IFCT/INDB, then USDA, then OFF.
// Query may be Hindi or English. Empty query is refused.
std::vector<FoodSearchHit> rank_foods(const std::vector<CatalogFood>& catalog,
                                      std::string_view query, const UserId& user_id,
                                      std::string_view locale = "en");

// Catalog id, or USDA fdc_id as an alias. Scales to amount_g (default 100).
// Missing nutrients stay missing.
struct FoodMacros {
    CatalogFood food;
    double amount_g = 100;
    Nutrients nutrients;
};

}  // namespace swasthyam
