import assert from "node:assert/strict";
import { describe, test } from "node:test";
import {
  CORE_TOOLS,
  TOOL_GROUP_NAMES,
  TOOL_GROUPS,
  allV1Tools,
  parseToolGroups,
  toolsForSelection,
} from "../src/tool-groups.js";

describe("tool groups", () => {
  test("every v1 tool belongs to exactly one group or to the core set", () => {
    const grouped = [
      ...CORE_TOOLS,
      ...TOOL_GROUP_NAMES.flatMap((g) => TOOL_GROUPS[g].tools),
    ];
    assert.equal(new Set(grouped).size, grouped.length);
    assert.deepEqual([...allV1Tools()].sort(), [...grouped].sort());
  });

  test("plain /mcp serves every tool", () => {
    const parsed = parseToolGroups(null);
    assert.equal(parsed.ok, true);
    if (!parsed.ok) return;
    assert.equal(parsed.groups, null);
    assert.deepEqual(toolsForSelection(null).sort(), allV1Tools().sort());
  });

  test("a subset always includes the core tools", () => {
    const parsed = parseToolGroups("meals,water");
    assert.equal(parsed.ok, true);
    if (!parsed.ok) return;
    const tools = toolsForSelection(parsed.groups);
    for (const name of CORE_TOOLS) assert.ok(tools.includes(name));
    assert.ok(tools.includes("log_meal"));
    assert.ok(tools.includes("log_water"));
    assert.ok(!tools.includes("log_weight"));
  });

  test("unknown or empty selection is refused and names the valid groups", () => {
    const unknown = parseToolGroups("meals,photos");
    assert.equal(unknown.ok, false);
    if (unknown.ok) return;
    assert.match(unknown.error, /meals/);
    assert.match(unknown.error, /foods/);

    const empty = parseToolGroups("");
    assert.equal(empty.ok, false);

    const proto = parseToolGroups("constructor");
    assert.equal(proto.ok, false);
  });

  test("group names are case-insensitive, unique, and returned in contract order", () => {
    const parsed = parseToolGroups("WATER, meals, meals");
    assert.equal(parsed.ok, true);
    if (!parsed.ok) return;
    assert.deepEqual(parsed.groups, ["meals", "water"]);
  });

  test("group names are the public URL contract", () => {
    assert.deepEqual([...TOOL_GROUP_NAMES], [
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
    ]);
  });

  test("v1 skips photo search, widgets, and phase-3 tools", () => {
    const tools = allV1Tools();
    for (const absent of [
      "search_food_photo",
      "start_meal_import",
      "set_widget_display",
    ]) {
      assert.ok(!tools.includes(absent), absent);
    }
    assert.ok(tools.includes("bulk_import_meals"));
    assert.ok(tools.includes("search_foods"));
  });
});
