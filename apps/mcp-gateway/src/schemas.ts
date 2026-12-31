import { z } from "zod";
import { notImplemented } from "./errors.js";

export function blankAsAbsent<T extends z.ZodType>(_schema: T): z.ZodTypeAny {
  return notImplemented("blankAsAbsent");
}

export function blankStringAsAbsent<T extends z.ZodType>(_schema: T): z.ZodTypeAny {
  return notImplemented("blankStringAsAbsent");
}

function pendingSchema(name: string): z.ZodTypeAny {
  return {
    parse: () => notImplemented(name),
    safeParse: () => notImplemented(name),
  } as unknown as z.ZodTypeAny;
}

export const logMealInput: z.ZodTypeAny = pendingSchema("logMealInput");
export const updateMealInput: z.ZodTypeAny = pendingSchema("updateMealInput");
export const searchFoodsInput: z.ZodTypeAny = pendingSchema("searchFoodsInput");
export const getFoodMacrosInput: z.ZodTypeAny = pendingSchema("getFoodMacrosInput");
export const lookupBarcodeInput: z.ZodTypeAny = pendingSchema("lookupBarcodeInput");
export const setNutritionGoalsInput: z.ZodTypeAny = pendingSchema("setNutritionGoalsInput");
export const bulkImportMealsInput: z.ZodTypeAny = pendingSchema("bulkImportMealsInput");
export const logWaterInput: z.ZodTypeAny = pendingSchema("logWaterInput");
export const setTimezoneInput: z.ZodTypeAny = pendingSchema("setTimezoneInput");

export function optionalNutrientFields(): string[] {
  return notImplemented("optionalNutrientFields");
}
