import { ToolError } from "./errors.js";
import type { NutritiondClient } from "./backend.js";
import { formatMeal, type MealView } from "./format.js";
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
import { allV1Tools } from "./tool-groups.js";

export type ToolContext = {
  userId: string;
  backend: NutritiondClient;
  alcoholTracking: boolean;
};

export type ToolResult = {
  text: string;
  structuredContent?: unknown;
  isError?: boolean;
};

const KNOWN_TOOLS = new Set(allV1Tools());

function stripCallerUserId(args: Record<string, unknown>): Record<string, unknown> {
  const { user_id: _userIdSnake, userId: _userIdCamel, ...rest } = args;
  return rest;
}

function omitUndefined(value: unknown): unknown {
  if (Array.isArray(value)) return value.map(omitUndefined);
  if (value && typeof value === "object") {
    const out: Record<string, unknown> = {};
    for (const [key, entry] of Object.entries(value as Record<string, unknown>)) {
      if (entry !== undefined) out[key] = omitUndefined(entry);
    }
    return out;
  }
  return value;
}

function parseOrThrow(schema: { parse: (input: unknown) => unknown }, args: unknown): unknown {
  try {
    return schema.parse(args);
  } catch (err) {
    const message = err instanceof Error ? err.message : "invalid input";
    throw new ToolError(message);
  }
}

function asRecord(value: unknown): Record<string, unknown> {
  return value && typeof value === "object" && !Array.isArray(value)
    ? (value as Record<string, unknown>)
    : {};
}

function firstId(args: Record<string, unknown>, keys: string[]): string {
  for (const key of keys) {
    const value = args[key];
    if (typeof value === "string" && value.length > 0) return value;
  }
  throw new ToolError(`missing ${keys[0]}`);
}

function encode(value: string): string {
  if (value === "." || value === "..") {
    throw new ToolError("id is invalid");
  }
  return encodeURIComponent(value);
}

function query(params: Record<string, string | undefined>): string {
  const search = new URLSearchParams();
  for (const [key, value] of Object.entries(params)) {
    if (value !== undefined && value !== "") search.set(key, value);
  }
  const text = search.toString();
  return text ? `?${text}` : "";
}

function mealView(value: unknown): MealView | null {
  const row = asRecord(value);
  if (typeof row.description !== "string") return null;
  return {
    id: typeof row.id === "string" ? row.id : "",
    description: row.description,
    calories: typeof row.calories === "number" ? row.calories : null,
    alcohol_g: typeof row.alcohol_g === "number" ? row.alcohol_g : null,
    fiber_g: typeof row.fiber_g === "number" ? row.fiber_g : null,
  };
}

function stripAlcohol(value: unknown): unknown {
  if (Array.isArray(value)) return value.map(stripAlcohol);
  if (value && typeof value === "object") {
    const out: Record<string, unknown> = {};
    for (const [key, entry] of Object.entries(value as Record<string, unknown>)) {
      if (key === "alcohol_g") continue;
      out[key] = stripAlcohol(entry);
    }
    return out;
  }
  return value;
}

function structuredFor(data: unknown, ctx: ToolContext, keepAlcohol = false): unknown {
  return keepAlcohol || ctx.alcoholTracking ? data : stripAlcohol(data);
}

function resultFrom(data: unknown, ctx: ToolContext, keepAlcohol = false): ToolResult {
  const visible = structuredFor(data, ctx, keepAlcohol);
  const meal = mealView(data);
  if (meal) {
    return {
      text: formatMeal(meal, { alcoholTracking: keepAlcohol || ctx.alcoholTracking }),
      structuredContent: visible,
    };
  }
  if (Array.isArray(data)) {
    const visibleEntries = Array.isArray(visible) ? visible : data;
    const lines = data.map((entry, index) => {
      const view = mealView(entry);
      return view
        ? formatMeal(view, { alcoholTracking: keepAlcohol || ctx.alcoholTracking })
        : JSON.stringify(visibleEntries[index]);
    });
    return { text: lines.join("\n") || "[]", structuredContent: visible };
  }
  return {
    text: typeof data === "string" ? data : JSON.stringify(visible ?? {}),
    structuredContent: visible,
  };
}

const NUTRIENT_KEYS = [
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

function savedMealRows(data: unknown): Record<string, unknown>[] {
  if (Array.isArray(data)) return data.map(asRecord);
  const row = asRecord(data);
  if (Array.isArray(row.saved_meals)) return row.saved_meals.map(asRecord);
  if (typeof row.id === "string" || typeof row.saved_meal_id === "string") return [row];
  return [];
}

function findSavedMeal(data: unknown, id: string): Record<string, unknown> | null {
  for (const row of savedMealRows(data)) {
    if (row.id === id || row.saved_meal_id === id) return row;
  }
  return null;
}

function flattenSavedItem(item: unknown): Record<string, unknown> {
  const row = asRecord(item);
  const nutrients = asRecord(row.nutrients);
  const out: Record<string, unknown> = { ...row };
  for (const [key, value] of Object.entries(nutrients)) {
    if (out[key] === undefined) out[key] = value;
  }
  delete out.nutrients;
  delete out.sources;
  delete out.position;
  return out;
}

function nutrientSource(row: Record<string, unknown>): Record<string, unknown> {
  const nested = asRecord(row.nutrients);
  return Object.keys(nested).length > 0 ? nested : row;
}

function storedMealBody(existing: Record<string, unknown>): Record<string, unknown> {
  const body: Record<string, unknown> = {};
  if (typeof existing.description === "string" && existing.description.length > 0) {
    body.description = existing.description;
  } else if (typeof existing.name === "string" && existing.name.length > 0) {
    body.description = existing.name;
  }
  if (existing.meal_type !== undefined) body.meal_type = existing.meal_type;
  if (existing.notes !== undefined) body.notes = existing.notes;
  if (existing.logged_at !== undefined) body.logged_at = existing.logged_at;
  const items = Array.isArray(existing.items) ? existing.items : [];
  if (items.length > 0) {
    body.items = items.map(flattenSavedItem);
    return body;
  }
  if (existing.food_ref !== undefined) body.food_ref = existing.food_ref;
  const nutrients = nutrientSource(existing);
  for (const key of NUTRIENT_KEYS) {
    if (nutrients[key] !== undefined && nutrients[key] !== null) body[key] = nutrients[key];
  }
  return body;
}

function callerSentNutrients(parsed: Record<string, unknown>): boolean {
  return NUTRIENT_KEYS.some((key) => parsed[key] !== undefined);
}

function mergeSavedMealUpdate(
  existing: Record<string, unknown>,
  parsed: Record<string, unknown>,
): Record<string, unknown> {
  const body = storedMealBody(existing);
  const name = parsed.name ?? existing.name;
  if (typeof name !== "string" || name.length === 0) {
    throw new ToolError("saved meal name is invalid");
  }
  body.name = name;
  for (const key of ["description", "logged_at", "meal_type", "notes"] as const) {
    if (parsed[key] !== undefined) body[key] = parsed[key];
  }
  const storedItems = Array.isArray(existing.items) ? existing.items : [];
  if (parsed.items !== undefined) {
    body.items = parsed.items;
    for (const key of NUTRIENT_KEYS) delete body[key];
    delete body.food_ref;
  } else if (storedItems.length > 0) {
    if (callerSentNutrients(parsed)) {
      throw new ToolError("totals-only update is refused when the meal has items");
    }
    if (parsed.food_ref !== undefined) {
      throw new ToolError("a meal-level food_ref cannot sit beside items");
    }
    for (const key of NUTRIENT_KEYS) delete body[key];
    delete body.food_ref;
  } else if (callerSentNutrients(parsed) || parsed.food_ref !== undefined) {
    delete body.items;
    for (const key of NUTRIENT_KEYS) {
      if (parsed[key] !== undefined) body[key] = parsed[key];
    }
    if (parsed.food_ref !== undefined) body.food_ref = parsed.food_ref;
  }
  delete body.user_id;
  delete body.userId;
  delete body.id;
  delete body.saved_meal_id;
  return body;
}

function rejectIgnoredOnly(
  parsed: Record<string, unknown>,
  understood: string[],
  ignored: string[],
): void {
  const hasUnderstood = understood.some((key) => parsed[key] !== undefined);
  const hasIgnored = ignored.some((key) => parsed[key] !== undefined);
  if (!hasUnderstood && hasIgnored) {
    throw new ToolError(`this tool accepts ${understood.join(", ")}`);
  }
}

async function backendCall(
  ctx: ToolContext,
  method: string,
  path: string,
  body?: unknown,
  keepAlcohol = false,
): Promise<ToolResult> {
  const data = await ctx.backend.call(ctx.userId, method, path, body);
  return resultFrom(data, ctx, keepAlcohol);
}

export async function callTool(
  name: string,
  args: Record<string, unknown>,
  ctx: ToolContext,
): Promise<ToolResult> {
  if (!KNOWN_TOOLS.has(name)) {
    return { text: `unknown tool: ${name}`, isError: true };
  }
  const input = stripCallerUserId(args ?? {});
  try {
    switch (name) {
      case "get_current_time":
        return await backendCall(ctx, "GET", "/v1/time");
      case "get_profile":
        return await backendCall(ctx, "GET", "/v1/profile");
      case "set_timezone": {
        const parsed = asRecord(parseOrThrow(setTimezoneInput, input));
        return await backendCall(ctx, "POST", "/v1/profile/timezone", omitUndefined(parsed));
      }
      case "log_meal": {
        const parsed = parseOrThrow(logMealInput, input);
        return await backendCall(ctx, "POST", "/v1/meals", omitUndefined(parsed));
      }
      case "update_meal": {
        const parsed = asRecord(parseOrThrow(updateMealInput, input));
        const mealId = String(parsed.meal_id);
        const { meal_id: _mealId, ...body } = parsed;
        return await backendCall(ctx, "PATCH", `/v1/meals/${encode(mealId)}`, omitUndefined(body));
      }
      case "delete_meal": {
        const parsed = asRecord(parseOrThrow(deleteMealInput, input));
        return await backendCall(ctx, "DELETE", `/v1/meals/${encode(String(parsed.meal_id))}`);
      }
      case "get_meals_today":
        return await backendCall(ctx, "GET", "/v1/meals");
      case "get_meals_by_date": {
        const parsed = asRecord(parseOrThrow(getMealsByDateInput, input));
        return await backendCall(ctx, "GET", `/v1/meals${query({ date: String(parsed.date) })}`);
      }
      case "get_meals_by_date_range": {
        const parsed = asRecord(parseOrThrow(getMealsByDateRangeInput, input));
        return await backendCall(
          ctx,
          "GET",
          `/v1/meals${query({ start: String(parsed.start_date), end: String(parsed.end_date) })}`,
        );
      }
      case "search_meals": {
        const parsed = asRecord(parseOrThrow(searchMealsInput, input));
        return await backendCall(ctx, "GET", `/v1/meals/search${query({ q: String(parsed.query) })}`);
      }
      case "bulk_import_meals": {
        const parsed = parseOrThrow(bulkImportMealsInput, input);
        return await backendCall(ctx, "POST", "/v1/meals/import", omitUndefined(parsed));
      }
      case "save_meal": {
        const parsed = parseOrThrow(saveMealInput, input);
        return await backendCall(ctx, "POST", "/v1/saved-meals", omitUndefined(parsed));
      }
      case "get_saved_meals":
        return await backendCall(ctx, "GET", "/v1/saved-meals");
      case "log_saved_meal": {
        const parsed = asRecord(parseOrThrow(logSavedMealInput, input));
        return await backendCall(ctx, "POST", "/v1/saved-meals/log", omitUndefined(parsed));
      }
      case "update_saved_meal": {
        const parsed = asRecord(parseOrThrow(updateSavedMealInput, input));
        const id = firstId(parsed, ["saved_meal_id", "id"]);
        encode(id);
        const listed = await ctx.backend.call(ctx.userId, "GET", "/v1/saved-meals");
        const existing = findSavedMeal(listed, id);
        if (!existing) throw new ToolError("saved meal not found");
        const body = mergeSavedMealUpdate(existing, parsed);
        return await backendCall(
          ctx,
          "PATCH",
          `/v1/saved-meals/${encode(id)}`,
          omitUndefined(body),
        );
      }
      case "delete_saved_meal": {
        const parsed = asRecord(parseOrThrow(savedMealIdInput, input));
        const id = firstId(parsed, ["saved_meal_id", "id"]);
        return await backendCall(ctx, "DELETE", `/v1/saved-meals/${encode(id)}`);
      }
      case "plan_meal": {
        const parsed = parseOrThrow(planMealInput, input);
        return await backendCall(ctx, "POST", "/v1/plans", omitUndefined(parsed));
      }
      case "get_meal_plan": {
        const parsed = asRecord(parseOrThrow(mealPlanRangeInput, input));
        return await backendCall(
          ctx,
          "GET",
          `/v1/plans${query({
            start: parsed.start_date ? String(parsed.start_date) : undefined,
            end: parsed.end_date ? String(parsed.end_date) : undefined,
          })}`,
        );
      }
      case "confirm_planned_meal": {
        const parsed = asRecord(parseOrThrow(confirmPlannedMealInput, input));
        const id = firstId(parsed, ["planned_meal_id", "plan_id", "id"]);
        return await backendCall(ctx, "POST", `/v1/plans/${encode(id)}/confirm`, omitUndefined(parsed));
      }
      case "update_planned_meal": {
        const parsed = asRecord(parseOrThrow(updatePlannedMealInput, input));
        const id = firstId(parsed, ["planned_meal_id", "plan_id", "id"]);
        return await backendCall(ctx, "PATCH", `/v1/plans/${encode(id)}`, omitUndefined(parsed));
      }
      case "delete_planned_meal": {
        const parsed = asRecord(parseOrThrow(plannedMealIdInput, input));
        const id = firstId(parsed, ["planned_meal_id", "plan_id", "id"]);
        return await backendCall(ctx, "DELETE", `/v1/plans/${encode(id)}`);
      }
      case "lookup_barcode": {
        const parsed = asRecord(parseOrThrow(lookupBarcodeInput, input));
        return await backendCall(ctx, "GET", `/v1/foods/barcode/${encode(String(parsed.barcode))}`);
      }
      case "search_foods": {
        const parsed = asRecord(parseOrThrow(searchFoodsInput, input));
        return await backendCall(
          ctx,
          "GET",
          `/v1/foods/search${query({
            q: String(parsed.query),
            locale: parsed.locale ? String(parsed.locale) : undefined,
          })}`,
        );
      }
      case "get_food_macros": {
        const parsed = asRecord(parseOrThrow(getFoodMacrosInput, input));
        const id = parsed.food_id ?? parsed.fdc_id;
        const amount =
          parsed.amount_g !== undefined ? query({ amount_g: String(parsed.amount_g) }) : "";
        return await backendCall(ctx, "GET", `/v1/foods/${encode(String(id))}${amount}`);
      }
      case "log_water": {
        const parsed = parseOrThrow(logWaterInput, input);
        return await backendCall(ctx, "POST", "/v1/water", omitUndefined(parsed));
      }
      case "get_water_today":
        return await backendCall(ctx, "GET", "/v1/water");
      case "get_water_by_date": {
        const parsed = asRecord(parseOrThrow(waterDateInput, input));
        return await backendCall(ctx, "GET", `/v1/water${query({ date: String(parsed.date) })}`);
      }
      case "delete_water": {
        const parsed = asRecord(parseOrThrow(waterIdInput, input));
        const id = firstId(parsed, ["water_id", "id"]);
        return await backendCall(ctx, "DELETE", `/v1/water/${encode(id)}`);
      }
      case "log_weight": {
        const parsed = asRecord(parseOrThrow(logWeightInput, input));
        return await backendCall(ctx, "POST", "/v1/weight", omitUndefined(parsed));
      }
      case "get_weight_today":
        return await backendCall(ctx, "GET", "/v1/weight");
      case "get_weight_by_date": {
        const parsed = asRecord(parseOrThrow(weightDateInput, input));
        return await backendCall(ctx, "GET", `/v1/weight${query({ date: String(parsed.date) })}`);
      }
      case "get_weight_by_date_range": {
        const parsed = asRecord(parseOrThrow(weightRangeInput, input));
        return await backendCall(
          ctx,
          "GET",
          `/v1/weight${query({ start: String(parsed.start_date), end: String(parsed.end_date) })}`,
        );
      }
      case "get_weight_trends":
        return await backendCall(ctx, "GET", "/v1/weight/trends");
      case "update_weight": {
        const parsed = asRecord(parseOrThrow(weightIdInput, input));
        const id = firstId(parsed, ["weight_id", "id"]);
        return await backendCall(ctx, "PATCH", `/v1/weight/${encode(id)}`, omitUndefined(parsed));
      }
      case "delete_weight": {
        const parsed = asRecord(parseOrThrow(weightIdInput, input));
        const id = firstId(parsed, ["weight_id", "id"]);
        return await backendCall(ctx, "DELETE", `/v1/weight/${encode(id)}`);
      }
      case "set_weight_unit": {
        const parsed = parseOrThrow(setWeightUnitInput, input);
        return await backendCall(ctx, "POST", "/v1/profile/weight-unit", omitUndefined(parsed));
      }
      case "log_body_measurement": {
        const parsed = parseOrThrow(logBodyInput, input);
        return await backendCall(ctx, "POST", "/v1/body", omitUndefined(parsed));
      }
      case "get_body_measurements":
        return await backendCall(ctx, "GET", "/v1/body");
      case "update_body_measurement": {
        const parsed = asRecord(parseOrThrow(bodyIdInput, input));
        const id = firstId(parsed, ["measurement_id", "id"]);
        return await backendCall(ctx, "PATCH", `/v1/body/${encode(id)}`, omitUndefined(parsed));
      }
      case "delete_body_measurement": {
        const parsed = asRecord(parseOrThrow(bodyIdInput, input));
        const id = firstId(parsed, ["measurement_id", "id"]);
        return await backendCall(ctx, "DELETE", `/v1/body/${encode(id)}`);
      }
      case "set_length_unit": {
        const parsed = parseOrThrow(setLengthUnitInput, input);
        return await backendCall(ctx, "POST", "/v1/profile/length-unit", omitUndefined(parsed));
      }
      case "log_active_calories": {
        const parsed = parseOrThrow(logActivityInput, input);
        return await backendCall(ctx, "POST", "/v1/activity", omitUndefined(parsed));
      }
      case "get_active_calories": {
        const parsed = asRecord(parseOrThrow(activityDateInput, input));
        return await backendCall(
          ctx,
          "GET",
          `/v1/activity${query({
            date: parsed.date ? String(parsed.date) : undefined,
            start: parsed.start_date ? String(parsed.start_date) : undefined,
            end: parsed.end_date ? String(parsed.end_date) : undefined,
          })}`,
        );
      }
      case "delete_active_calories": {
        const parsed = asRecord(parseOrThrow(activityIdInput, input));
        const id = firstId(parsed, ["activity_id", "id"]);
        return await backendCall(ctx, "DELETE", `/v1/activity/${encode(id)}`);
      }
      case "set_activity_credit": {
        const parsed = parseOrThrow(setActivityCreditInput, input);
        return await backendCall(ctx, "POST", "/v1/profile/activity-credit", omitUndefined(parsed));
      }
      case "log_sleep": {
        const parsed = parseOrThrow(logSleepInput, input);
        return await backendCall(ctx, "POST", "/v1/sleep", omitUndefined(parsed));
      }
      case "get_sleep": {
        const parsed = asRecord(parseOrThrow(sleepQueryInput, input));
        return await backendCall(
          ctx,
          "GET",
          `/v1/sleep${query({
            date: parsed.date ? String(parsed.date) : undefined,
            start: parsed.start_date ? String(parsed.start_date) : undefined,
            end: parsed.end_date ? String(parsed.end_date) : undefined,
          })}`,
        );
      }
      case "delete_sleep": {
        const parsed = asRecord(parseOrThrow(sleepIdInput, input));
        const id = firstId(parsed, ["sleep_id", "id"]);
        return await backendCall(ctx, "DELETE", `/v1/sleep/${encode(id)}`);
      }
      case "set_nutrition_goals": {
        const parsed = parseOrThrow(setNutritionGoalsInput, input);
        return await backendCall(ctx, "POST", "/v1/goals", omitUndefined(parsed));
      }
      case "get_nutrition_goals":
        return await backendCall(ctx, "GET", "/v1/goals");
      case "get_goal_progress":
        return await backendCall(ctx, "GET", "/v1/goals/progress");
      case "get_nutrition_summary": {
        const parsed = asRecord(parseOrThrow(nutritionSummaryInput, input));
        rejectIgnoredOnly(parsed, ["start_date", "end_date"], ["days"]);
        return await backendCall(
          ctx,
          "GET",
          `/v1/summary${query({
            start: parsed.start_date ? String(parsed.start_date) : undefined,
            end: parsed.end_date ? String(parsed.end_date) : undefined,
          })}`,
        );
      }
      case "get_digest": {
        const parsed = asRecord(parseOrThrow(digestInput, input));
        rejectIgnoredOnly(parsed, ["period"], ["start_date", "end_date", "days"]);
        return await backendCall(
          ctx,
          "GET",
          `/v1/digest${query({
            period: parsed.period ? String(parsed.period) : undefined,
          })}`,
        );
      }
      case "get_trends": {
        const parsed = asRecord(parseOrThrow(trendsInput, input));
        rejectIgnoredOnly(parsed, ["days"], ["start_date", "end_date"]);
        return await backendCall(
          ctx,
          "GET",
          `/v1/trends${query({
            days: parsed.days !== undefined ? String(parsed.days) : undefined,
          })}`,
        );
      }
      case "get_meal_patterns": {
        const parsed = asRecord(parseOrThrow(mealPatternsInput, input));
        rejectIgnoredOnly(parsed, ["days"], ["start_date", "end_date"]);
        return await backendCall(
          ctx,
          "GET",
          `/v1/meal-patterns${query({
            days: parsed.days !== undefined ? String(parsed.days) : undefined,
          })}`,
        );
      }
      case "set_language": {
        const parsed = parseOrThrow(setLanguageInput, input);
        return await backendCall(ctx, "POST", "/v1/profile/language", omitUndefined(parsed));
      }
      case "set_alcohol_tracking": {
        const parsed = parseOrThrow(setAlcoholTrackingInput, input);
        return await backendCall(ctx, "POST", "/v1/profile/alcohol-tracking", omitUndefined(parsed));
      }
      case "export_all_data":
        return await backendCall(ctx, "GET", "/v1/export", undefined, true);
      case "delete_account": {
        const parsed = asRecord(parseOrThrow(deleteAccountInput, input));
        if (parsed.confirm !== true) {
          throw new ToolError("confirm must be true");
        }
        return await backendCall(ctx, "DELETE", "/v1/account");
      }
      default:
        return { text: `unknown tool: ${name}`, isError: true };
    }
  } catch (err) {
    const text = err instanceof Error ? err.message : String(err);
    return { text, isError: true };
  }
}
