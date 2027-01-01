export type MealView = {
  id: string;
  description: string;
  calories: number | null;
  alcohol_g: number | null;
  fiber_g: number | null;
};

export function missingNutrientNote(nutrient: string): string {
  return `${nutrient} not recorded`;
}

export function formatMeal(meal: MealView, opts: { alcoholTracking: boolean }): string {
  const parts: string[] = [meal.description];
  if (meal.calories === null || meal.calories === undefined) {
    parts.push(missingNutrientNote("calories"));
  } else {
    parts.push(`${meal.calories} kcal`);
  }
  if (meal.fiber_g === null || meal.fiber_g === undefined) {
    parts.push(missingNutrientNote("fiber_g"));
  } else {
    parts.push(`fiber ${meal.fiber_g} g`);
  }
  if (opts.alcoholTracking) {
    if (meal.alcohol_g === null || meal.alcohol_g === undefined) {
      parts.push(missingNutrientNote("alcohol_g"));
    } else {
      parts.push(`alcohol ${meal.alcohol_g} g`);
    }
  }
  return parts.join(", ");
}
