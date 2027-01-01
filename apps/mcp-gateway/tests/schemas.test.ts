import assert from "node:assert/strict";
import { describe, test } from "node:test";
import { z } from "zod";
import {
  blankAsAbsent,
  blankStringAsAbsent,
  bulkImportMealsInput,
  confirmPlannedMealInput,
  deleteAccountInput,
  getFoodMacrosInput,
  logMealInput,
  logWaterInput,
  lookupBarcodeInput,
  optionalNutrientFields,
  planMealInput,
  plannedMealIdInput,
  saveMealInput,
  searchFoodsInput,
  setNutritionGoalsInput,
  setTimezoneInput,
  updateMealInput,
  updatePlannedMealInput,
  updateSavedMealInput,
} from "../src/schemas.js";
import { assertRefused } from "./helpers.js";

describe("blank numeric inputs", () => {
  test("null and blank strings are absent, never 0", () => {
    const schema = blankAsAbsent(z.coerce.number().optional());
    assert.equal(schema.parse(null), undefined);
    assert.equal(schema.parse(""), undefined);
    assert.equal(schema.parse("  "), undefined);
    assert.equal(schema.parse(undefined), undefined);
    assert.equal(schema.parse(0), 0);
    assert.equal(schema.parse("12.5"), 12.5);
  });

  test("goal null still means clear, blank string is absent", () => {
    const schema = blankStringAsAbsent(z.number().nullable().optional());
    assert.equal(schema.parse(null), null);
    assert.equal(schema.parse(""), undefined);
    assert.equal(schema.parse(2000), 2000);
  });
});

describe("tool input schemas", () => {
  test("log_meal accepts totals or items, household units, and a food_ref", () => {
    const totals = logMealInput.parse({
      description: "dal chawal",
      calories: 650,
      protein_g: 22,
      carbs_g: 90,
      fat_g: 12,
    });
    assert.equal(totals.description, "dal chawal");

    const items = logMealInput.parse({
      description: "thali",
      items: [
        {
          name: "roti",
          amount: 2,
          unit: "roti",
          calories: 240,
          protein_g: 8,
          carbs_g: 44,
          fat_g: 4,
        },
        {
          name: "dal",
          amount: 1,
          unit: "katori",
          calories: 180,
          protein_g: 10,
          carbs_g: 20,
          fat_g: 4,
        },
      ],
    });
    assert.equal(items.items.length, 2);
    assert.equal(items.items[1].unit, "katori");

    const withRef = logMealInput.parse({
      description: "atta roti",
      calories: 120,
      protein_g: 4,
      carbs_g: 22,
      fat_g: 2,
      food_ref: { source: "ifct", id: "ifct-atta", amount_g: 40 },
    });
    assert.equal(withRef.food_ref.source, "ifct");
    assert.equal(withRef.food_ref.id, "ifct-atta");

    const blankFiber = logMealInput.parse({
      description: "rice",
      calories: 200,
      protein_g: 4,
      carbs_g: 44,
      fat_g: 0.4,
      fiber_g: null,
    });
    assert.equal(blankFiber.fiber_g, undefined);
  });

  test("log_meal, save_meal, plan_meal, and update_meal refuse items beside meal totals or a meal-level food_ref", () => {
    const item = {
      name: "roti",
      amount: 2,
      unit: "roti",
      calories: 240,
      protein_g: 8,
      carbs_g: 44,
      fat_g: 4,
    };
    const foodRef = { source: "ifct", id: "ifct-atta", amount_g: 40 };
    assertRefused(() =>
      logMealInput.parse({
        description: "thali",
        items: [item],
        calories: 240,
        protein_g: 8,
        carbs_g: 44,
        fat_g: 4,
      }),
    );
    assertRefused(() =>
      logMealInput.parse({
        description: "thali",
        items: [item],
        food_ref: foodRef,
      }),
    );
    assertRefused(() =>
      saveMealInput.parse({
        name: "Thali",
        description: "thali",
        items: [item],
        calories: 240,
      }),
    );
    assertRefused(() =>
      planMealInput.parse({
        description: "thali",
        planned_for: "2026-03-16",
        items: [item],
        food_ref: foodRef,
      }),
    );
    assertRefused(() =>
      updateMealInput.parse({
        meal_id: "meal-1",
        items: [item],
        calories: 240,
      }),
    );
    const itemsOnly = logMealInput.parse({ description: "thali", items: [item] });
    assert.equal(itemsOnly.items.length, 1);
    const totalsOnly = logMealInput.parse({
      description: "dal chawal",
      calories: 650,
      protein_g: 22,
      carbs_g: 90,
      fat_g: 12,
    });
    assert.equal(totalsOnly.calories, 650);
    const updateItems = updateMealInput.parse({ meal_id: "meal-1", items: [item] });
    assert.equal(updateItems.items.length, 1);
    const updateTotals = updateMealInput.parse({ meal_id: "meal-1", calories: 220 });
    assert.equal(updateTotals.calories, 220);
  });

  test("log_meal refuses a negative nutrient and drops a caller user_id", () => {
    assertRefused(() =>
      logMealInput.parse({
        description: "rice",
        calories: 200,
        protein_g: 4,
        carbs_g: 44,
        fat_g: 0.4,
        fiber_g: -1,
      }),
    );
    const parsed = logMealInput.parse({
      description: "dal",
      calories: 100,
      protein_g: 5,
      carbs_g: 10,
      fat_g: 2,
      user_id: "attacker",
    });
    assert.equal(parsed.user_id, undefined);
  });

  test("update_meal keeps a blank optional nutrient absent", () => {
    const parsed = updateMealInput.parse({
      meal_id: "meal-1",
      fiber_g: "",
    });
    assert.equal(parsed.fiber_g, undefined);
  });

  test("search_foods accepts Hindi or English and an optional locale", () => {
    assert.equal(searchFoodsInput.parse({ query: "roti" }).query, "roti");
    assert.equal(searchFoodsInput.parse({ query: "रोटी", locale: "hi" }).locale, "hi");
    assertRefused(() => searchFoodsInput.parse({ query: "" }));
  });

  test("get_food_macros takes a catalog id, with fdc_id as an alias", () => {
    assert.equal(getFoodMacrosInput.parse({ food_id: "ifct-atta" }).food_id, "ifct-atta");
    assert.equal(getFoodMacrosInput.parse({ fdc_id: "168878" }).fdc_id, "168878");
    assertRefused(() => getFoodMacrosInput.parse({}));
  });

  test("lookup_barcode requires a barcode string", () => {
    assert.equal(lookupBarcodeInput.parse({ barcode: "8901058852334" }).barcode, "8901058852334");
    assertRefused(() => lookupBarcodeInput.parse({}));
  });

  test("set_nutrition_goals treats null as clear", () => {
    const parsed = setNutritionGoalsInput.parse({ daily_calories: null });
    assert.equal(parsed.daily_calories, null);
    const blank = setNutritionGoalsInput.parse({ daily_calories: "" });
    assert.equal(blank.daily_calories, undefined);
  });

  test("bulk_import_meals keeps a blank nutrient absent", () => {
    const parsed = bulkImportMealsInput.parse({
      rows: [{ description: "poha", calories: 300, fiber_g: "" }],
    });
    assert.equal(parsed.rows[0].fiber_g, undefined);
  });

  test("log_water requires a positive millilitre amount", () => {
    assert.equal(logWaterInput.parse({ amount_ml: 250 }).amount_ml, 250);
    assertRefused(() => logWaterInput.parse({ amount_ml: 0 }));
    assertRefused(() => logWaterInput.parse({}));
  });

  test("set_timezone requires an IANA timezone", () => {
    assert.equal(setTimezoneInput.parse({ timezone: "Asia/Kolkata" }).timezone, "Asia/Kolkata");
    assertRefused(() => setTimezoneInput.parse({}));
  });

  test("update_planned_meal keeps meal fields and confirm_planned_meal keeps logged_at", () => {
    const updated = updatePlannedMealInput.parse({
      planned_meal_id: "plan-1",
      description: "dal",
      planned_for: "2026-03-16",
      meal_type: "lunch",
      notes: "less oil",
    });
    assert.equal(updated.description, "dal");
    assert.equal(updated.planned_for, "2026-03-16");
    assert.equal(updated.meal_type, "lunch");
    assert.equal(updated.notes, "less oil");
    const confirmed = confirmPlannedMealInput.parse({
      planned_meal_id: "plan-1",
      logged_at: "2026-03-16T12:00:00Z",
    });
    assert.equal(confirmed.logged_at, "2026-03-16T12:00:00Z");
    const deleted = plannedMealIdInput.parse({
      planned_meal_id: "plan-1",
      description: "dal",
    });
    assert.equal(deleted.planned_meal_id, "plan-1");
    assert.equal((deleted as { description?: string }).description, undefined);
  });

  test("update_saved_meal accepts a rename or replacement meal fields", () => {
    const renamed = updateSavedMealInput.parse({ saved_meal_id: "saved-1", name: "Poha bowl" });
    assert.equal(renamed.name, "Poha bowl");
    const replaced = updateSavedMealInput.parse({
      id: "saved-1",
      description: "upma",
      calories: 220,
      protein_g: 6,
      carbs_g: 40,
      fat_g: 4,
    });
    assert.equal(replaced.calories, 220);
    assertRefused(() => updateSavedMealInput.parse({ saved_meal_id: "saved-1", name: "" }));
    assertRefused(() => updateSavedMealInput.parse({ name: "Poha bowl" }));
  });

  test("delete_account requires confirm true", () => {
    assert.equal(deleteAccountInput.parse({ confirm: true }).confirm, true);
    assertRefused(() => deleteAccountInput.parse({}));
    assertRefused(() => deleteAccountInput.parse({ confirm: false }));
  });

  test("optional nutrient fields are the ones a blank must not turn into 0", () => {
    const fields = optionalNutrientFields();
    for (const name of [
      "fiber_g",
      "sugar_g",
      "added_sugar_g",
      "saturated_fat_g",
      "trans_fat_g",
      "sodium_mg",
      "caffeine_mg",
      "alcohol_g",
    ]) {
      assert.ok(fields.includes(name), name);
    }
    assert.equal(fields.includes("calories"), false);
  });
});
