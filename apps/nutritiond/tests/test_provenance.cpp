#include "harness.hpp"
#include "support.hpp"
#include "swasthyam/provenance.hpp"

using namespace swasthyam;

TEST(tolerance_uses_floor_or_one_percent) {
    CHECK_NEAR(tolerance_for("protein_g", 10), 0.5, 0.001);
    CHECK_NEAR(tolerance_for("protein_g", 80), 0.8, 0.001);
    CHECK_NEAR(tolerance_for("calories", 50), 1.0, 0.001);
    CHECK_NEAR(tolerance_for("calories", 400), 4.0, 0.001);
    CHECK_NEAR(tolerance_for("sodium_mg", 50), 1.0, 0.001);
}

TEST(usda_food_ref_needs_amount_g) {
    FoodRef ref;
    ref.source = FoodSource::usda;
    ref.id = "12345";
    CHECK_THROWS(parse_food_ref(ref));
    ref.amount_g = 150;
    auto parsed = parse_food_ref(ref);
    CHECK_EQ(parsed.id, "12345");
}

TEST(off_food_ref_needs_exactly_one_amount) {
    FoodRef ref;
    ref.source = FoodSource::off;
    ref.id = "8901234567890";
    CHECK_THROWS(parse_food_ref(ref));
    ref.amount_g = 30;
    ref.servings = 1;
    CHECK_THROWS(parse_food_ref(ref));
    ref.amount_g.reset();
    auto parsed = parse_food_ref(ref);
    CHECK_NEAR(*parsed.servings, 1, 0.001);
}

TEST(ifct_and_catalog_ids_are_accepted) {
    FoodRef ref;
    ref.source = FoodSource::ifct;
    ref.id = "A015";
    ref.amount_g = 40;
    auto parsed = parse_food_ref(ref);
    CHECK(parsed.source == FoodSource::ifct);
}

TEST(meal_level_food_ref_cannot_sit_beside_items) {
    assert_food_ref_placement(false, true);
    CHECK_THROWS(assert_food_ref_placement(true, true));
}

TEST(matching_record_labels_usda_mismatch_labels_estimate) {
    ReferenceRecord rec;
    rec.source = FoodSource::usda;
    rec.id = "111";
    rec.name = "Rice, cooked";
    rec.per_100g = true;
    rec.values = macros(130, 2.7, 28, 0.3);

    FoodRef ref;
    ref.source = FoodSource::usda;
    ref.id = "111";
    ref.amount_g = 100;

    ProvenanceInput in;
    in.values = macros(130, 2.7, 28, 0.3);
    in.ref = ref;
    in.record = &rec;
    auto ok = resolve_nutrient_sources(in);
    CHECK(ok.sources.calories.has_value());
    CHECK(ok.sources.calories->source == NutrientSource::usda);

    in.values.calories = 400;  // does not match 130
    auto bad = resolve_nutrient_sources(in);
    CHECK(bad.sources.calories->source == NutrientSource::estimate);
    CHECK(bad.sources.protein_g->source == NutrientSource::usda);
}

TEST(missing_record_value_cannot_verify) {
    ReferenceRecord rec;
    rec.source = FoodSource::ifct;
    rec.id = "A015";
    rec.name = "Wheat flour";
    rec.values.calories = 320;
    rec.values.protein_g = 12;
    rec.values.carbs_g = 70;
    rec.values.fat_g = 1.5;
    // fiber missing on the record

    FoodRef ref;
    ref.source = FoodSource::ifct;
    ref.id = "A015";
    ref.amount_g = 100;

    ProvenanceInput in;
    in.values = rec.values;
    in.values.fiber_g = 11;
    in.ref = ref;
    in.record = &rec;
    auto out = resolve_nutrient_sources(in);
    CHECK(out.sources.fiber_g->source == NutrientSource::estimate);
}

TEST(user_stated_beats_estimate_but_not_a_verified_record) {
    ProvenanceInput in;
    in.values = macros(200, 10, 20, 5);
    in.user_stated = {"calories", "protein_g"};
    auto out = resolve_nutrient_sources(in);
    CHECK(out.sources.calories->source == NutrientSource::user);
    CHECK(out.sources.carbs_g->source == NutrientSource::estimate);
}

TEST(serving_ref_without_a_serving_size_stays_an_estimate) {
    ReferenceRecord rec;
    rec.source = FoodSource::off;
    rec.id = "8901234567890";
    rec.name = "Biscuit";
    rec.per_100g = true;
    rec.values = macros(450, 6, 70, 16);

    FoodRef ref;
    ref.source = FoodSource::off;
    ref.id = rec.id;
    ref.servings = 1;

    ProvenanceInput in;
    in.values = rec.values;
    in.ref = ref;
    in.record = &rec;
    auto out = resolve_nutrient_sources(in);
    CHECK(out.sources.calories.has_value());
    CHECK(out.sources.calories->source == NutrientSource::estimate);
}

TEST(catalog_miss_still_writes_estimates) {
    ProvenanceInput in;
    in.values = macros(200, 10, 20, 5);
    FoodRef ref;
    ref.source = FoodSource::usda;
    ref.id = "999";
    ref.amount_g = 100;
    in.ref = ref;
    in.record = nullptr;
    auto out = resolve_nutrient_sources(in);
    CHECK(out.sources.calories->source == NutrientSource::estimate);
}

TEST(estimated_off_added_sugar_never_verifies_as_off) {
    ReferenceRecord rec;
    rec.source = FoodSource::off;
    rec.id = "8901234567890";
    rec.name = "Biscuit";
    rec.per_100g = true;
    rec.values = macros(450, 6, 70, 16);
    rec.values.sugar_g = 22;
    rec.values.added_sugar_g = 20;
    rec.added_sugar_estimated = true;

    FoodRef ref;
    ref.source = FoodSource::off;
    ref.id = rec.id;
    ref.amount_g = 100;

    ProvenanceInput in;
    in.values = rec.values;
    in.ref = ref;
    in.record = &rec;
    auto out = resolve_nutrient_sources(in);
    CHECK(out.sources.calories->source == NutrientSource::off);
    CHECK(out.sources.added_sugar_g->source == NutrientSource::estimate);
}

TEST(nutrient_with_no_value_gets_no_label) {
    ProvenanceInput in;
    in.values = macros(200, 10, 20, 5);
    auto out = resolve_nutrient_sources(in);
    CHECK(!out.sources.fiber_g.has_value());
}
