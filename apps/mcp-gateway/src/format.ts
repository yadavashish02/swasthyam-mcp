import { notImplemented } from "./errors.js";

export type MealView = {
  id: string;
  description: string;
  calories: number | null;
  alcohol_g: number | null;
  fiber_g: number | null;
};

export function formatMeal(
  _meal: MealView,
  _opts: { alcoholTracking: boolean },
): string {
  return notImplemented("formatMeal");
}

export function missingNutrientNote(_nutrient: string): string {
  return notImplemented("missingNutrientNote");
}
