import { z } from "zod";
import {
  activityDateInput,
  activityIdInput,
  bodyIdInput,
  bulkImportMealsInput,
  confirmPlannedMealInput,
  deleteAccountInput,
  deleteMealInput,
  digestInput,
  getFoodMacrosInput,
  getMealsByDateInput,
  getMealsByDateRangeInput,
  logActivityInput,
  logBodyInput,
  logMealInput,
  logSavedMealInput,
  logSleepInput,
  logWaterInput,
  logWeightInput,
  lookupBarcodeInput,
  mealPatternsInput,
  mealPlanRangeInput,
  nutritionSummaryInput,
  planMealInput,
  plannedMealIdInput,
  saveMealInput,
  savedMealIdInput,
  searchFoodsInput,
  searchMealsInput,
  setActivityCreditInput,
  setAlcoholTrackingInput,
  setLanguageInput,
  setLengthUnitInput,
  setNutritionGoalsInput,
  setTimezoneInput,
  setWeightUnitInput,
  sleepIdInput,
  sleepQueryInput,
  trendsInput,
  updateMealInput,
  updatePlannedMealInput,
  updateSavedMealInput,
  waterDateInput,
  waterIdInput,
  weightDateInput,
  weightIdInput,
  weightRangeInput,
} from "./schemas.js";

const emptyInput = z.object({});

const TOOL_INPUTS: Record<string, z.ZodTypeAny> = {
  get_current_time: emptyInput,
  get_profile: emptyInput,
  set_timezone: setTimezoneInput,
  log_meal: logMealInput,
  update_meal: updateMealInput,
  delete_meal: deleteMealInput,
  get_meals_today: emptyInput,
  get_meals_by_date: getMealsByDateInput,
  get_meals_by_date_range: getMealsByDateRangeInput,
  search_meals: searchMealsInput,
  bulk_import_meals: bulkImportMealsInput,
  save_meal: saveMealInput,
  get_saved_meals: emptyInput,
  log_saved_meal: logSavedMealInput,
  update_saved_meal: updateSavedMealInput,
  delete_saved_meal: savedMealIdInput,
  plan_meal: planMealInput,
  get_meal_plan: mealPlanRangeInput,
  confirm_planned_meal: confirmPlannedMealInput,
  update_planned_meal: updatePlannedMealInput,
  delete_planned_meal: plannedMealIdInput,
  lookup_barcode: lookupBarcodeInput,
  search_foods: searchFoodsInput,
  get_food_macros: getFoodMacrosInput,
  log_water: logWaterInput,
  get_water_today: emptyInput,
  get_water_by_date: waterDateInput,
  delete_water: waterIdInput,
  log_weight: logWeightInput,
  get_weight_today: emptyInput,
  get_weight_by_date: weightDateInput,
  get_weight_by_date_range: weightRangeInput,
  get_weight_trends: emptyInput,
  update_weight: weightIdInput,
  delete_weight: weightIdInput,
  set_weight_unit: setWeightUnitInput,
  log_body_measurement: logBodyInput,
  get_body_measurements: emptyInput,
  update_body_measurement: bodyIdInput,
  delete_body_measurement: bodyIdInput,
  set_length_unit: setLengthUnitInput,
  log_active_calories: logActivityInput,
  get_active_calories: activityDateInput,
  delete_active_calories: activityIdInput,
  set_activity_credit: setActivityCreditInput,
  log_sleep: logSleepInput,
  get_sleep: sleepQueryInput,
  delete_sleep: sleepIdInput,
  set_nutrition_goals: setNutritionGoalsInput,
  get_nutrition_goals: emptyInput,
  get_goal_progress: emptyInput,
  get_nutrition_summary: nutritionSummaryInput,
  get_digest: digestInput,
  get_trends: trendsInput,
  get_meal_patterns: mealPatternsInput,
  set_language: setLanguageInput,
  set_alcohol_tracking: setAlcoholTrackingInput,
  export_all_data: emptyInput,
  delete_account: deleteAccountInput,
};

type JsonSchema = Record<string, unknown>;

function defOf(schema: z.ZodTypeAny): { typeName: string } & Record<string, unknown> {
  return schema._def as { typeName: string } & Record<string, unknown>;
}

function isOptional(schema: z.ZodTypeAny): boolean {
  const def = defOf(schema);
  if (def.typeName === "ZodOptional" || def.typeName === "ZodDefault") return true;
  if (def.typeName === "ZodEffects") return isOptional(def.schema as z.ZodTypeAny);
  if (def.typeName === "ZodNullable") return isOptional(def.innerType as z.ZodTypeAny);
  return false;
}

function jsonSchemaFromZod(schema: z.ZodTypeAny): JsonSchema {
  const def = defOf(schema);
  switch (def.typeName) {
    case "ZodEffects":
      return jsonSchemaFromZod(def.schema as z.ZodTypeAny);
    case "ZodOptional":
    case "ZodDefault":
      return jsonSchemaFromZod(def.innerType as z.ZodTypeAny);
    case "ZodNullable": {
      const inner = jsonSchemaFromZod(def.innerType as z.ZodTypeAny);
      return { anyOf: [inner, { type: "null" }] };
    }
    case "ZodString":
      return { type: "string" };
    case "ZodNumber":
      return { type: "number" };
    case "ZodBoolean":
      return { type: "boolean" };
    case "ZodLiteral":
      return { const: def.value, type: typeof def.value };
    case "ZodEnum":
      return { type: "string", enum: def.values };
    case "ZodArray":
      return { type: "array", items: jsonSchemaFromZod(def.type as z.ZodTypeAny) };
    case "ZodUnion": {
      const options = (def.options as z.ZodTypeAny[]).map(jsonSchemaFromZod);
      return { anyOf: options };
    }
    case "ZodIntersection":
      return mergeObjects(
        jsonSchemaFromZod(def.left as z.ZodTypeAny),
        jsonSchemaFromZod(def.right as z.ZodTypeAny),
      );
    case "ZodObject": {
      const shape = (schema as z.AnyZodObject).shape as Record<string, z.ZodTypeAny>;
      const properties: Record<string, JsonSchema> = {};
      const required: string[] = [];
      for (const [key, value] of Object.entries(shape)) {
        properties[key] = jsonSchemaFromZod(value);
        if (!isOptional(value)) required.push(key);
      }
      const unknownKeys = def.unknownKeys;
      return {
        type: "object",
        properties,
        ...(required.length > 0 ? { required } : {}),
        additionalProperties: unknownKeys === "passthrough",
      };
    }
    default:
      return {};
  }
}

function mergeObjects(left: JsonSchema, right: JsonSchema): JsonSchema {
  const properties = {
    ...((left.properties as Record<string, JsonSchema> | undefined) ?? {}),
    ...((right.properties as Record<string, JsonSchema> | undefined) ?? {}),
  };
  const required = [
    ...new Set([
      ...((left.required as string[] | undefined) ?? []),
      ...((right.required as string[] | undefined) ?? []),
    ]),
  ];
  return {
    type: "object",
    properties,
    ...(required.length > 0 ? { required } : {}),
    additionalProperties: Boolean(left.additionalProperties) || Boolean(right.additionalProperties),
  };
}

const MEAL_TOTAL_SCHEMA_KEYS = [
  "calories",
  "protein_g",
  "carbs_g",
  "fat_g",
  "fiber_g",
  "sugar_g",
  "added_sugar_g",
  "saturated_fat_g",
  "trans_fat_g",
  "sodium_mg",
  "caffeine_mg",
  "alcohol_g",
] as const;

function refuseItemsBesideMealTotals(schema: JsonSchema, includeFoodRef: boolean): JsonSchema {
  const conflicts: JsonSchema[] = MEAL_TOTAL_SCHEMA_KEYS.map((key) => ({
    required: ["items", key],
  }));
  if (includeFoodRef) conflicts.push({ required: ["items", "food_ref"] });
  return {
    ...schema,
    not: { anyOf: conflicts },
  };
}

function withMealRequirements(name: string, schema: JsonSchema): JsonSchema {
  if (name === "update_meal") {
    return refuseItemsBesideMealTotals(schema, false);
  }
  if (name !== "log_meal" && name !== "save_meal" && name !== "plan_meal") return schema;
  const required = new Set((schema.required as string[] | undefined) ?? []);
  required.add("description");
  if (name === "save_meal") required.add("name");
  if (name === "plan_meal") required.add("planned_for");
  return refuseItemsBesideMealTotals(
    {
      ...schema,
      required: [...required],
      oneOf: [
        { required: ["items"] },
        { required: ["calories", "protein_g", "carbs_g", "fat_g"] },
      ],
    },
    true,
  );
}

export function inputSchemaFor(toolName: string): JsonSchema {
  const schema = TOOL_INPUTS[toolName] ?? emptyInput;
  return withMealRequirements(toolName, jsonSchemaFromZod(schema));
}
