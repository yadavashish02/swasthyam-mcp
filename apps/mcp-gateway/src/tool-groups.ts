export const TOOL_GROUP_NAMES = [
  "meals",
  "import",
  "saved",
  "plans",
  "foods",
  "water",
  "weight",
  "body",
  "activity",
  "sleep",
  "goals",
  "insights",
  "settings",
  "account",
] as const;

export type ToolGroup = (typeof TOOL_GROUP_NAMES)[number];

export const CORE_TOOLS = ["get_current_time", "get_profile", "set_timezone"] as const;

export const TOOL_GROUPS: Record<ToolGroup, { tools: readonly string[] }> = {
  meals: {
    tools: [
      "log_meal",
      "update_meal",
      "delete_meal",
      "get_meals_today",
      "get_meals_by_date",
      "get_meals_by_date_range",
      "search_meals",
    ],
  },
  import: { tools: ["bulk_import_meals"] },
  saved: {
    tools: [
      "save_meal",
      "get_saved_meals",
      "log_saved_meal",
      "update_saved_meal",
      "delete_saved_meal",
    ],
  },
  plans: {
    tools: [
      "plan_meal",
      "get_meal_plan",
      "confirm_planned_meal",
      "update_planned_meal",
      "delete_planned_meal",
    ],
  },
  foods: { tools: ["lookup_barcode", "search_foods", "get_food_macros"] },
  water: { tools: ["log_water", "get_water_today", "get_water_by_date", "delete_water"] },
  weight: {
    tools: [
      "log_weight",
      "get_weight_today",
      "get_weight_by_date",
      "get_weight_by_date_range",
      "get_weight_trends",
      "update_weight",
      "delete_weight",
      "set_weight_unit",
    ],
  },
  body: {
    tools: [
      "log_body_measurement",
      "get_body_measurements",
      "update_body_measurement",
      "delete_body_measurement",
      "set_length_unit",
    ],
  },
  activity: {
    tools: [
      "log_active_calories",
      "get_active_calories",
      "delete_active_calories",
      "set_activity_credit",
    ],
  },
  sleep: { tools: ["log_sleep", "get_sleep", "delete_sleep"] },
  goals: { tools: ["set_nutrition_goals", "get_nutrition_goals", "get_goal_progress"] },
  insights: {
    tools: ["get_nutrition_summary", "get_digest", "get_trends", "get_meal_patterns"],
  },
  settings: { tools: ["set_language", "set_alcohol_tracking"] },
  account: { tools: ["export_all_data", "delete_account"] },
};

export type ParsedToolGroups =
  | { ok: true; groups: ToolGroup[] | null }
  | { ok: false; error: string };

const KNOWN_GROUPS: ReadonlySet<string> = new Set(TOOL_GROUP_NAMES);

function availableGroupsMessage(): string {
  return `Available groups: ${TOOL_GROUP_NAMES.join(", ")}. Without the tools parameter every tool is available.`;
}

// null groups means the full /mcp list. Unknown or empty selection is refused.
export function parseToolGroups(raw: string | null | undefined): ParsedToolGroups {
  if (raw === null || raw === undefined) return { ok: true, groups: null };

  const names = new Set(
    raw
      .split(/[\s,]+/)
      .filter((v) => v.length > 0)
      .map((v) => v.toLowerCase()),
  );
  const unknown = [...names].filter((n) => !KNOWN_GROUPS.has(n));
  if (unknown.length > 0) {
    const echoed = unknown
      .slice(0, 5)
      .map((n) => JSON.stringify(n.slice(0, 40)))
      .join(", ");
    return {
      ok: false,
      error: `Unknown tool group in the URL's tools parameter: ${echoed}. ${availableGroupsMessage()}`,
    };
  }
  if (names.size === 0) {
    return {
      ok: false,
      error: `The URL's tools parameter names no tool group. ${availableGroupsMessage()}`,
    };
  }
  return {
    ok: true,
    groups: TOOL_GROUP_NAMES.filter((g) => names.has(g)),
  };
}

export function allV1Tools(): string[] {
  return [...CORE_TOOLS, ...TOOL_GROUP_NAMES.flatMap((g) => [...TOOL_GROUPS[g].tools])];
}

export function toolsForSelection(groups: ToolGroup[] | null): string[] {
  if (groups === null) return allV1Tools();
  return [...CORE_TOOLS, ...groups.flatMap((g) => [...TOOL_GROUPS[g].tools])];
}
