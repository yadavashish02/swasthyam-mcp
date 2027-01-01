import { z } from "zod";

function isBlankString(value: unknown): boolean {
  return typeof value === "string" && value.trim() === "";
}

export function blankAsAbsent<T extends z.ZodType>(schema: T): z.ZodTypeAny {
  return z.preprocess(
    (value) => (value === null || isBlankString(value) ? undefined : value),
    schema,
  );
}

export function blankStringAsAbsent<T extends z.ZodType>(schema: T): z.ZodTypeAny {
  return z.preprocess((value) => (isBlankString(value) ? undefined : value), schema);
}

const OPTIONAL_NUTRIENT_FIELDS = [
  "fiber_g",
  "sugar_g",
  "added_sugar_g",
  "saturated_fat_g",
  "trans_fat_g",
  "sodium_mg",
  "caffeine_mg",
  "alcohol_g",
] as const;

export function optionalNutrientFields(): string[] {
  return [...OPTIONAL_NUTRIENT_FIELDS];
}

const optionalNutrient = blankAsAbsent(z.coerce.number().min(0).optional());
const requiredMacro = z.coerce.number().min(0);

const MEAL_TOTAL_KEYS = [
  "calories",
  "protein_g",
  "carbs_g",
  "fat_g",
  ...OPTIONAL_NUTRIENT_FIELDS,
] as const;

function mealHasItems(value: { items?: unknown }): boolean {
  return Array.isArray(value.items) && value.items.length > 0;
}

function mealTotalsSent(value: Record<string, unknown>): boolean {
  return MEAL_TOTAL_KEYS.some((key) => value[key] !== undefined);
}

function refuseItemsBesideTotals(
  value: Record<string, unknown> & { items?: unknown; food_ref?: unknown },
  ctx: z.RefinementCtx,
  checkFoodRef: boolean,
): boolean {
  if (!mealHasItems(value)) return false;
  if (mealTotalsSent(value)) {
    ctx.addIssue({
      code: z.ZodIssueCode.custom,
      message: "items and meal totals cannot be sent together",
      path: ["items"],
    });
  }
  if (checkFoodRef && value.food_ref !== undefined) {
    ctx.addIssue({
      code: z.ZodIssueCode.custom,
      message: "a meal-level food_ref cannot sit beside items",
      path: ["food_ref"],
    });
  }
  return true;
}

const nutrientShape = {
  calories: blankAsAbsent(requiredMacro.optional()),
  protein_g: blankAsAbsent(requiredMacro.optional()),
  carbs_g: blankAsAbsent(requiredMacro.optional()),
  fat_g: blankAsAbsent(requiredMacro.optional()),
  fiber_g: optionalNutrient,
  sugar_g: optionalNutrient,
  added_sugar_g: optionalNutrient,
  saturated_fat_g: optionalNutrient,
  trans_fat_g: optionalNutrient,
  sodium_mg: optionalNutrient,
  caffeine_mg: optionalNutrient,
  alcohol_g: optionalNutrient,
};

const foodRefInput = z
  .object({
    source: z.string().min(1),
    id: z.union([z.string().min(1), z.number()]),
    amount_g: blankAsAbsent(z.coerce.number().positive().optional()),
    servings: blankAsAbsent(z.coerce.number().positive().optional()),
  })
  .passthrough();

const mealItemInput = z.object({
  name: z.string().min(1),
  amount: blankAsAbsent(z.coerce.number().positive().optional()),
  unit: z.string().optional(),
  ...nutrientShape,
  food_ref: foodRefInput.optional(),
});

export const logMealInput: z.ZodTypeAny = z
  .object({
    description: z.string().min(1),
    logged_at: z.string().optional(),
    meal_type: z.string().optional(),
    notes: z.string().optional(),
    items: z.array(mealItemInput).min(1).optional(),
    food_ref: foodRefInput.optional(),
    calories: blankAsAbsent(requiredMacro.optional()),
    protein_g: blankAsAbsent(requiredMacro.optional()),
    carbs_g: blankAsAbsent(requiredMacro.optional()),
    fat_g: blankAsAbsent(requiredMacro.optional()),
    fiber_g: optionalNutrient,
    sugar_g: optionalNutrient,
    added_sugar_g: optionalNutrient,
    saturated_fat_g: optionalNutrient,
    trans_fat_g: optionalNutrient,
    sodium_mg: optionalNutrient,
    caffeine_mg: optionalNutrient,
    alcohol_g: optionalNutrient,
  })
  .superRefine((value, ctx) => {
    if (refuseItemsBesideTotals(value, ctx, true)) return;
    for (const key of ["calories", "protein_g", "carbs_g", "fat_g"] as const) {
      if (value[key] === undefined) {
        ctx.addIssue({
          code: z.ZodIssueCode.custom,
          message: `${key} is required when items are omitted`,
          path: [key],
        });
      }
    }
  });

export const updateMealInput: z.ZodTypeAny = z
  .object({
    meal_id: z.string().min(1),
    description: z.string().min(1).optional(),
    logged_at: z.string().optional(),
    meal_type: z.string().optional(),
    notes: z.string().optional(),
    items: z.array(mealItemInput).min(1).optional(),
    calories: blankAsAbsent(requiredMacro.optional()),
    protein_g: blankAsAbsent(requiredMacro.optional()),
    carbs_g: blankAsAbsent(requiredMacro.optional()),
    fat_g: blankAsAbsent(requiredMacro.optional()),
    fiber_g: optionalNutrient,
    sugar_g: optionalNutrient,
    added_sugar_g: optionalNutrient,
    saturated_fat_g: optionalNutrient,
    trans_fat_g: optionalNutrient,
    sodium_mg: optionalNutrient,
    caffeine_mg: optionalNutrient,
    alcohol_g: optionalNutrient,
  })
  .superRefine((value, ctx) => {
    refuseItemsBesideTotals(value, ctx, false);
  });

export const searchFoodsInput: z.ZodTypeAny = z.object({
  query: z.string().min(1),
  locale: z.string().min(1).optional(),
});

export const getFoodMacrosInput: z.ZodTypeAny = z
  .object({
    food_id: z.union([z.string().min(1), z.number()]).optional(),
    fdc_id: z.union([z.string().min(1), z.number()]).optional(),
    amount_g: blankAsAbsent(z.coerce.number().positive().optional()),
  })
  .superRefine((value, ctx) => {
    if (value.food_id === undefined && value.fdc_id === undefined) {
      ctx.addIssue({
        code: z.ZodIssueCode.custom,
        message: "food_id or fdc_id is required",
      });
    }
  });

export const lookupBarcodeInput: z.ZodTypeAny = z.object({
  barcode: z.string().min(1),
});

const goalNumber = blankStringAsAbsent(z.coerce.number().min(0).nullable().optional());

export const setNutritionGoalsInput: z.ZodTypeAny = z.object({
  daily_calories: goalNumber,
  daily_protein_g: goalNumber,
  daily_carbs_g: goalNumber,
  daily_fat_g: goalNumber,
  daily_fiber_g: goalNumber,
  daily_sugar_g: goalNumber,
  daily_added_sugar_g: goalNumber,
  daily_sodium_mg: goalNumber,
  daily_water_ml: goalNumber,
  daily_alcohol_g: goalNumber,
  daily_caffeine_mg: goalNumber,
  target_weight_g: goalNumber,
});

export const bulkImportMealsInput: z.ZodTypeAny = z.object({
  rows: z
    .array(
      z.object({
        description: z.string().optional(),
        logged_at: z.string().optional(),
        timezone: z.string().optional(),
        meal_type: z.string().optional(),
        calories: blankAsAbsent(requiredMacro.optional()),
        protein_g: blankAsAbsent(requiredMacro.optional()),
        carbs_g: blankAsAbsent(requiredMacro.optional()),
        fat_g: blankAsAbsent(requiredMacro.optional()),
        fiber_g: optionalNutrient,
        sugar_g: optionalNutrient,
        added_sugar_g: optionalNutrient,
        saturated_fat_g: optionalNutrient,
        trans_fat_g: optionalNutrient,
        sodium_mg: optionalNutrient,
        caffeine_mg: optionalNutrient,
        alcohol_g: optionalNutrient,
      }),
    )
    .min(1),
});

export const logWaterInput: z.ZodTypeAny = z.object({
  amount_ml: z.coerce.number().positive(),
  logged_at: z.string().optional(),
});

export const setTimezoneInput: z.ZodTypeAny = z.object({
  timezone: z.string().min(1),
});

export const deleteMealInput = z.object({ meal_id: z.string().min(1) });
export const getMealsByDateInput = z.object({ date: z.string().min(1) });
export const getMealsByDateRangeInput = z.object({
  start_date: z.string().min(1),
  end_date: z.string().min(1),
});
export const searchMealsInput = z.object({ query: z.string().min(1) });
export const saveMealInput = logMealInput.and(z.object({ name: z.string().min(1) }));
export const logSavedMealInput = z.object({
  name: z.string().min(1),
  servings: blankAsAbsent(z.coerce.number().positive().optional()),
});
export const savedMealIdInput = z.object({
  saved_meal_id: z.string().min(1).optional(),
  id: z.string().min(1).optional(),
  name: z.string().min(1).optional(),
});
export const updateSavedMealInput = z
  .object({
    saved_meal_id: z.string().min(1).optional(),
    id: z.string().min(1).optional(),
    name: z.string().min(1).optional(),
    description: z.string().min(1).optional(),
    logged_at: z.string().optional(),
    meal_type: z.string().optional(),
    notes: z.string().optional(),
    items: z.array(mealItemInput).min(1).optional(),
    food_ref: foodRefInput.optional(),
    calories: blankAsAbsent(requiredMacro.optional()),
    protein_g: blankAsAbsent(requiredMacro.optional()),
    carbs_g: blankAsAbsent(requiredMacro.optional()),
    fat_g: blankAsAbsent(requiredMacro.optional()),
    fiber_g: optionalNutrient,
    sugar_g: optionalNutrient,
    added_sugar_g: optionalNutrient,
    saturated_fat_g: optionalNutrient,
    trans_fat_g: optionalNutrient,
    sodium_mg: optionalNutrient,
    caffeine_mg: optionalNutrient,
    alcohol_g: optionalNutrient,
  })
  .superRefine((value, ctx) => {
    if (value.saved_meal_id === undefined && value.id === undefined) {
      ctx.addIssue({
        code: z.ZodIssueCode.custom,
        message: "saved_meal_id or id is required",
      });
    }
  });
export const planMealInput = logMealInput.and(z.object({ planned_for: z.string().min(1) }));
export const mealPlanRangeInput = z.object({
  start_date: z.string().min(1).optional(),
  end_date: z.string().min(1).optional(),
});
export const plannedMealIdInput = z.object({
  planned_meal_id: z.string().min(1).optional(),
  plan_id: z.string().min(1).optional(),
  id: z.string().min(1).optional(),
});
export const updatePlannedMealInput = plannedMealIdInput.extend({
  description: z.string().min(1).optional(),
  planned_for: z.string().min(1).optional(),
  meal_type: z.string().optional(),
  notes: z.string().optional(),
});
export const confirmPlannedMealInput = plannedMealIdInput.extend({
  logged_at: z.string().optional(),
});
export const waterDateInput = z.object({ date: z.string().min(1) });
export const waterIdInput = z.object({
  water_id: z.string().min(1).optional(),
  id: z.string().min(1).optional(),
});
export const logWeightInput = z.object({
  value: z.coerce.number().positive().optional(),
  weight: z.coerce.number().positive().optional(),
  unit: z.enum(["kg", "lb"]).optional(),
  logged_at: z.string().optional(),
});
export const weightDateInput = z.object({ date: z.string().min(1) });
export const weightRangeInput = z.object({
  start_date: z.string().min(1),
  end_date: z.string().min(1),
});
export const weightIdInput = z.object({
  weight_id: z.string().min(1).optional(),
  id: z.string().min(1).optional(),
  value: z.coerce.number().positive().optional(),
  unit: z.enum(["kg", "lb"]).optional(),
});
export const setWeightUnitInput = z.object({
  unit: z.enum(["kg", "lb"]).nullable(),
});
export const logBodyInput = z.object({
  kind: z.string().min(1).optional(),
  site: z.string().min(1).optional(),
  value: z.coerce.number().positive(),
  unit: z.enum(["cm", "in"]).optional(),
  logged_at: z.string().optional(),
});
export const bodyIdInput = z.object({
  measurement_id: z.string().min(1).optional(),
  id: z.string().min(1).optional(),
  value: z.coerce.number().positive().optional(),
  unit: z.enum(["cm", "in"]).optional(),
});
export const setLengthUnitInput = z.object({
  unit: z.enum(["cm", "in"]).nullable(),
});
export const logActivityInput = z.object({
  calories: z.coerce.number().positive().optional(),
  active_calories: z.coerce.number().positive().optional(),
  logged_at: z.string().optional(),
});
export const activityDateInput = z.object({
  date: z.string().min(1).optional(),
  start_date: z.string().min(1).optional(),
  end_date: z.string().min(1).optional(),
});
export const activityIdInput = z.object({
  activity_id: z.string().min(1).optional(),
  id: z.string().min(1).optional(),
});
export const setActivityCreditInput = z.object({
  percent: z.coerce.number().min(0).max(100).nullable().optional(),
  activity_credit_pct: z.coerce.number().min(0).max(100).nullable().optional(),
});
export const logSleepInput = z.object({
  asleep_minutes: z.coerce.number().positive().optional(),
  duration_minutes: z.coerce.number().positive().optional(),
  logged_at: z.string().optional(),
});
export const sleepQueryInput = z.object({
  date: z.string().min(1).optional(),
  start_date: z.string().min(1).optional(),
  end_date: z.string().min(1).optional(),
});
export const sleepIdInput = z.object({
  sleep_id: z.string().min(1).optional(),
  id: z.string().min(1).optional(),
});
export const insightRangeInput = z.object({
  start_date: z.string().min(1).optional(),
  end_date: z.string().min(1).optional(),
  days: z.coerce.number().positive().optional(),
});
export const nutritionSummaryInput = z.object({
  start_date: z.string().min(1).optional(),
  end_date: z.string().min(1).optional(),
  days: z.coerce.number().positive().optional(),
});
export const trendsInput = z.object({
  days: z.coerce.number().positive().optional(),
  start_date: z.string().min(1).optional(),
  end_date: z.string().min(1).optional(),
});
export const digestInput = z.object({
  period: z.string().min(1).optional(),
  start_date: z.string().min(1).optional(),
  end_date: z.string().min(1).optional(),
  days: z.coerce.number().positive().optional(),
});
export const mealPatternsInput = z.object({
  days: z.coerce.number().positive().optional(),
  start_date: z.string().min(1).optional(),
  end_date: z.string().min(1).optional(),
});
export const setLanguageInput = z.object({ language: z.string().min(1) });
export const setAlcoholTrackingInput = z.object({
  enabled: z.boolean().optional(),
  alcohol_tracking: z.boolean().optional(),
});
export const deleteAccountInput = z.object({
  confirm: z.literal(true),
});
