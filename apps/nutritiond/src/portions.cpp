#include "swasthyam/portions.hpp"

#include "internal.hpp"

namespace swasthyam {
namespace {

std::string canon_unit(std::string_view unit) { return ascii_lower(trim_copy(unit)); }

std::optional<double> default_grams(std::string_view unit) {
    if (unit == "g") return 1.0;
    if (unit == "kg") return 1000.0;
    if (unit == "roti" || unit == "chapati" || unit == "phulka") return kDefaultRotiGrams;
    if (unit == "katori") return kDefaultKatoriGrams;
    if (unit == "idli") return kDefaultIdliGrams;
    if (unit == "cup") return kDefaultCupGrams;
    if (unit == "tbsp") return kDefaultTbspGrams;
    if (unit == "tsp") return kDefaultTspGrams;
    return std::nullopt;
}

}  // namespace

bool is_known_unit(std::string_view unit) { return default_grams(canon_unit(unit)).has_value(); }

double grams_for_amount(double amount, std::string_view unit, const std::vector<FoodPortion>& portions) {
    if (!finite_number(amount) || amount <= 0) invalid("amount must be positive");
    std::string u = canon_unit(unit);
    for (const auto& portion : portions) {
        if (canon_unit(portion.unit) == u) {
            if (portion.grams <= 0) invalid("portion grams must be positive");
            return amount * portion.grams;
        }
    }
    auto grams = default_grams(u);
    if (!grams) invalid("unknown unit");
    return amount * *grams;
}

}  // namespace swasthyam
