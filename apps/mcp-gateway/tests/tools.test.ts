import assert from "node:assert/strict";
import { describe, test } from "node:test";
import { NutritiondClient } from "../src/backend.js";
import { NotImplementedError } from "../src/errors.js";
import { formatMeal, missingNutrientNote } from "../src/format.js";
import { callTool } from "../src/tools.js";

function recordingBackend() {
  const calls: Array<{ userId: string; method: string; path: string; body?: unknown }> = [];
  const fetchImpl: typeof fetch = async (input, init) => {
    const url = new URL(String(input));
    calls.push({
      userId: new Headers(init?.headers).get("X-User-Id") ?? "",
      method: init?.method ?? "GET",
      path: url.pathname + url.search,
      body: init?.body ? JSON.parse(String(init.body)) : undefined,
    });
    return new Response(
      JSON.stringify({
        id: "meal-1",
        description: "dal chawal",
        calories: 650,
        protein_g: 22,
        carbs_g: 90,
        fat_g: 12,
        fiber_g: null,
        alcohol_g: 14,
        timezone: "Asia/Kolkata",
      }),
      { status: 200, headers: { "content-type": "application/json" } },
    );
  };
  return {
    calls,
    client: new NutritiondClient("http://127.0.0.1:8081", "s3cret", fetchImpl),
  };
}

const ctx = (backend: NutritiondClient, alcoholTracking = false) => ({
  userId: "user-a",
  backend,
  alcoholTracking,
});

describe("tool handlers", () => {
  test("log_meal validates input and posts to nutritiond as the token user", async () => {
    const backend = recordingBackend();
    const result = await callTool(
      "log_meal",
      {
        description: "dal chawal",
        calories: 650,
        protein_g: 22,
        carbs_g: 90,
        fat_g: 12,
        user_id: "attacker",
      },
      ctx(backend.client),
    );
    assert.equal(result.isError ?? false, false);
    assert.equal(backend.calls.length, 1);
    assert.equal(backend.calls[0].userId, "user-a");
    assert.equal(backend.calls[0].method, "POST");
    assert.equal(backend.calls[0].path, "/v1/meals");
    assert.equal((backend.calls[0].body as { description: string }).description, "dal chawal");
    assert.equal((backend.calls[0].body as { user_id?: string }).user_id, undefined);
  });

  test("search_foods forwards the query and locale to the catalog", async () => {
    const backend = recordingBackend();
    await callTool(
      "search_foods",
      { query: "रोटी", locale: "hi" },
      ctx(backend.client),
    );
    assert.equal(backend.calls.length, 1);
    assert.equal(backend.calls[0].method, "GET");
    const search = new URL(backend.calls[0].path, "http://127.0.0.1");
    assert.equal(search.pathname, "/v1/foods/search");
    assert.equal(search.searchParams.get("q"), "रोटी");
    assert.equal(search.searchParams.get("locale"), "hi");
  });

  test("lookup_barcode and get_food_macros read the catalog as the token user", async () => {
    const backend = recordingBackend();
    await callTool("lookup_barcode", { barcode: "8901058852334" }, ctx(backend.client));
    await callTool("get_food_macros", { food_id: "ifct-atta" }, ctx(backend.client));
    assert.equal(backend.calls[0].userId, "user-a");
    assert.equal(backend.calls[0].path, "/v1/foods/barcode/8901058852334");
    assert.equal(backend.calls[1].path, "/v1/foods/ifct-atta");
  });

  test("a blank optional nutrient is not forwarded as 0", async () => {
    const backend = recordingBackend();
    await callTool(
      "log_meal",
      {
        description: "rice",
        calories: 200,
        protein_g: 4,
        carbs_g: 44,
        fat_g: 0.4,
        fiber_g: null,
      },
      ctx(backend.client),
    );
    const body = backend.calls[0].body as { fiber_g?: unknown };
    assert.equal(body.fiber_g, undefined);
  });

  test("mixed meal items and meal-level totals are refused before a backend write", async () => {
    const backend = recordingBackend();
    const item = {
      name: "roti",
      amount: 2,
      unit: "roti",
      calories: 240,
      protein_g: 8,
      carbs_g: 44,
      fat_g: 4,
    };
    const cases: Array<[string, Record<string, unknown>]> = [
      [
        "log_meal",
        {
          description: "thali",
          items: [item],
          calories: 240,
          protein_g: 8,
          carbs_g: 44,
          fat_g: 4,
        },
      ],
      [
        "log_meal",
        {
          description: "thali",
          items: [item],
          food_ref: { source: "ifct", id: "ifct-atta", amount_g: 40 },
        },
      ],
      [
        "save_meal",
        {
          name: "Thali",
          description: "thali",
          items: [item],
          calories: 240,
        },
      ],
      [
        "plan_meal",
        {
          description: "thali",
          planned_for: "2026-03-16",
          items: [item],
          food_ref: { source: "ifct", id: "ifct-atta", amount_g: 40 },
        },
      ],
      [
        "update_meal",
        {
          meal_id: "meal-1",
          items: [item],
          calories: 240,
        },
      ],
    ];
    for (const [name, args] of cases) {
      let result;
      try {
        result = await callTool(name, args, ctx(backend.client));
      } catch (err) {
        if (err instanceof NotImplementedError) throw err;
        result = { isError: true, text: String(err) };
      }
      assert.equal(result.isError, true, name);
    }
    assert.equal(backend.calls.length, 0);
  });

  test("invalid log_meal input is an error and never reaches nutritiond", async () => {
    const backend = recordingBackend();
    let result;
    try {
      result = await callTool(
        "log_meal",
        { description: "rice", calories: 200, protein_g: 4, carbs_g: 44, fat_g: 0.4, fiber_g: -1 },
        ctx(backend.client),
      );
    } catch (err) {
      if (err instanceof NotImplementedError) throw err;
      result = { isError: true, text: String(err) };
    }
    assert.equal(result.isError, true);
    assert.equal(backend.calls.length, 0);
  });

  test("core profile tools stay scoped to the token user", async () => {
    const backend = recordingBackend();
    await callTool("get_current_time", {}, ctx(backend.client));
    await callTool("get_profile", {}, ctx(backend.client));
    await callTool("set_timezone", { timezone: "Asia/Kolkata" }, ctx(backend.client));
    assert.equal(backend.calls.length, 3);
    for (const call of backend.calls) assert.equal(call.userId, "user-a");
    assert.equal(backend.calls[0].method, "GET");
    assert.equal(backend.calls[1].path, "/v1/profile");
    assert.match(backend.calls[2].path, /\/v1\/profile/);
    assert.equal((backend.calls[2].body as { timezone: string }).timezone, "Asia/Kolkata");
  });

  test("get_meals_today reads the authenticated user's meals", async () => {
    const backend = recordingBackend();
    await callTool("get_meals_today", {}, ctx(backend.client));
    assert.equal(backend.calls[0].userId, "user-a");
    assert.equal(backend.calls[0].method, "GET");
    assert.match(backend.calls[0].path, /^\/v1\/meals/);
  });

  test("log_water posts millilitres for the token user", async () => {
    const backend = recordingBackend();
    await callTool("log_water", { amount_ml: 250 }, ctx(backend.client));
    assert.equal(backend.calls[0].userId, "user-a");
    assert.equal(backend.calls[0].method, "POST");
    assert.equal(backend.calls[0].path, "/v1/water");
    assert.equal((backend.calls[0].body as { amount_ml: number }).amount_ml, 250);
  });

  test("update_planned_meal forwards meal fields and confirm_planned_meal forwards logged_at", async () => {
    const backend = recordingBackend();
    await callTool(
      "update_planned_meal",
      {
        planned_meal_id: "plan-1",
        description: "dal",
        planned_for: "2026-03-16",
        meal_type: "lunch",
        notes: "less oil",
      },
      ctx(backend.client),
    );
    await callTool(
      "confirm_planned_meal",
      { planned_meal_id: "plan-1", logged_at: "2026-03-16T12:00:00Z" },
      ctx(backend.client),
    );
    await callTool("delete_planned_meal", { planned_meal_id: "plan-1" }, ctx(backend.client));
    assert.equal(backend.calls[0].method, "PATCH");
    assert.equal(backend.calls[0].path, "/v1/plans/plan-1");
    assert.deepEqual(backend.calls[0].body, {
      planned_meal_id: "plan-1",
      description: "dal",
      planned_for: "2026-03-16",
      meal_type: "lunch",
      notes: "less oil",
    });
    assert.equal(backend.calls[1].path, "/v1/plans/plan-1/confirm");
    assert.equal((backend.calls[1].body as { logged_at: string }).logged_at, "2026-03-16T12:00:00Z");
    assert.equal(backend.calls[2].method, "DELETE");
    assert.equal(backend.calls[2].path, "/v1/plans/plan-1");
  });

  test("delete_account requires confirm true and does not call the backend otherwise", async () => {
    const backend = recordingBackend();
    for (const args of [{}, { confirm: false }]) {
      let result;
      try {
        result = await callTool("delete_account", args, ctx(backend.client));
      } catch (err) {
        if (err instanceof NotImplementedError) throw err;
        result = { isError: true, text: String(err) };
      }
      assert.equal(result.isError, true);
    }
    assert.equal(backend.calls.length, 0);
    await callTool("delete_account", { confirm: true }, ctx(backend.client));
    assert.equal(backend.calls.length, 1);
    assert.equal(backend.calls[0].method, "DELETE");
    assert.equal(backend.calls[0].path, "/v1/account");
  });

  test("insight tools forward the query names each backend route reads", async () => {
    const backend = recordingBackend();
    await callTool(
      "get_nutrition_summary",
      { start_date: "2026-03-01", end_date: "2026-03-15" },
      ctx(backend.client),
    );
    await callTool("get_trends", { days: 7 }, ctx(backend.client));
    await callTool("get_digest", { period: "today" }, ctx(backend.client));
    await callTool("get_meal_patterns", { days: 7 }, ctx(backend.client));
    const summary = new URL(backend.calls[0].path, "http://127.0.0.1");
    assert.equal(summary.pathname, "/v1/summary");
    assert.equal(summary.searchParams.get("start"), "2026-03-01");
    assert.equal(summary.searchParams.get("end"), "2026-03-15");
    const trends = new URL(backend.calls[1].path, "http://127.0.0.1");
    assert.equal(trends.pathname, "/v1/trends");
    assert.equal(trends.searchParams.get("days"), "7");
    const digest = new URL(backend.calls[2].path, "http://127.0.0.1");
    assert.equal(digest.pathname, "/v1/digest");
    assert.equal(digest.searchParams.get("period"), "today");
    const patterns = new URL(backend.calls[3].path, "http://127.0.0.1");
    assert.equal(patterns.pathname, "/v1/meal-patterns");
    assert.equal(patterns.searchParams.get("days"), "7");
  });

  test("insight tools refuse a call that supplies only fields the route ignores", async () => {
    const backend = recordingBackend();
    const cases: Array<[string, Record<string, unknown>]> = [
      ["get_nutrition_summary", { days: 7 }],
      ["get_trends", { start_date: "2026-03-01", end_date: "2026-03-15" }],
      ["get_digest", { days: 7 }],
      ["get_meal_patterns", { start_date: "2026-03-01" }],
    ];
    for (const [name, args] of cases) {
      let result;
      try {
        result = await callTool(name, args, ctx(backend.client));
      } catch (err) {
        if (err instanceof NotImplementedError) throw err;
        result = { isError: true, text: String(err) };
      }
      assert.equal(result.isError, true, name);
    }
    assert.equal(backend.calls.length, 0);
  });

  test("alcohol_g is removed from structuredContent when tracking is off", async () => {
    const backend = recordingBackend();
    const hidden = await callTool("get_meals_today", {}, ctx(backend.client, false));
    const shown = await callTool("get_meals_today", {}, ctx(backend.client, true));
    assert.equal(hidden.text.includes("14"), false);
    assert.equal((hidden.structuredContent as { alcohol_g?: unknown }).alcohol_g, undefined);
    assert.equal(shown.text.includes("14"), true);
    assert.equal((shown.structuredContent as { alcohol_g?: unknown }).alcohol_g, 14);
  });

  test("tracking-off summary hides alcohol_g in text and structuredContent", async () => {
    const summary = {
      meal_count: 1,
      totals: { calories: 800, alcohol_g: 14 },
      alcohol_g: 14,
    };
    const backend = payloadBackend(summary);
    const hidden = await callTool("get_nutrition_summary", {}, ctx(backend.client, false));
    const shown = await callTool("get_nutrition_summary", {}, ctx(backend.client, true));
    assert.equal(hidden.text.includes("alcohol_g"), false);
    assert.equal(hidden.text.includes("14"), false);
    assert.equal(JSON.stringify(hidden.structuredContent).includes("alcohol_g"), false);
    assert.equal(shown.text.includes("alcohol_g"), true);
    assert.equal(shown.text.includes("14"), true);
    assert.equal(
      ((shown.structuredContent as { totals?: { alcohol_g?: unknown } }).totals ?? {}).alcohol_g,
      14,
    );
  });

  test("export_all_data keeps alcohol_g in text and structuredContent when tracking is off", async () => {
    const exported = {
      meals: [{ id: "meal-1", description: "beer", calories: 150, alcohol_g: 14 }],
      saved_meals: [],
    };
    const backend = payloadBackend(exported);
    const result = await callTool("export_all_data", {}, ctx(backend.client, false));
    assert.equal(result.text.includes("alcohol_g"), true);
    assert.equal(result.text.includes("14"), true);
    assert.equal(
      ((result.structuredContent as { meals: Array<{ alcohol_g?: unknown }> }).meals[0] ?? {})
        .alcohol_g,
      14,
    );
  });

  test("update_saved_meal rejects invalid input without a write", async () => {
    const backend = savedMealBackend();
    for (const args of [
      { saved_meal_id: "saved-1", name: "" },
      { saved_meal_id: "saved-1", name: 12 },
      { name: "Poha bowl" },
      { saved_meal_id: "saved-1", calories: -1 },
    ]) {
      let result;
      try {
        result = await callTool("update_saved_meal", args, ctx(backend.client));
      } catch (err) {
        if (err instanceof NotImplementedError) throw err;
        result = { isError: true, text: String(err) };
      }
      assert.equal(result.isError, true, JSON.stringify(args));
    }
    assert.equal(
      backend.calls.filter((call) => call.method === "PATCH").length,
      0,
    );
  });

  test("update_saved_meal rename-only keeps stored meal contents", async () => {
    const backend = savedMealBackend();
    const result = await callTool(
      "update_saved_meal",
      { saved_meal_id: "saved-1", name: "Poha bowl" },
      ctx(backend.client),
    );
    assert.equal(result.isError ?? false, false);
    const patch = backend.calls.find((call) => call.method === "PATCH");
    assert.ok(patch);
    assert.equal(patch!.path, "/v1/saved-meals/saved-1");
    const body = patch!.body as Record<string, unknown>;
    assert.equal(body.name, "Poha bowl");
    assert.equal(body.calories, 300);
    assert.equal(body.protein_g, 8);
    assert.equal(body.carbs_g, 50);
    assert.equal(body.fat_g, 6);
    assert.equal(body.user_id, undefined);
    assert.equal(body.saved_meal_id, undefined);
  });

  test("update_saved_meal can change contents", async () => {
    const backend = savedMealBackend();
    const result = await callTool(
      "update_saved_meal",
      {
        id: "saved-1",
        description: "upma",
        calories: 220,
        protein_g: 6,
        carbs_g: 40,
        fat_g: 4,
      },
      ctx(backend.client),
    );
    assert.equal(result.isError ?? false, false);
    const patch = backend.calls.find((call) => call.method === "PATCH");
    assert.ok(patch);
    const body = patch!.body as Record<string, unknown>;
    assert.equal(body.name, "Poha");
    assert.equal(body.description, "upma");
    assert.equal(body.calories, 220);
    assert.equal(body.protein_g, 6);
    assert.equal(body.carbs_g, 40);
    assert.equal(body.fat_g, 4);
  });

  test("update_saved_meal calories-only is refused when the saved meal has items", async () => {
    const backend = savedMealBackend(itemizedSavedMeal());
    let result;
    try {
      result = await callTool(
        "update_saved_meal",
        { saved_meal_id: "saved-1", calories: 220 },
        ctx(backend.client),
      );
    } catch (err) {
      if (err instanceof NotImplementedError) throw err;
      result = { isError: true, text: String(err) };
    }
    assert.equal(result.isError, true);
    assert.equal(
      backend.calls.filter((call) => call.method === "PATCH").length,
      0,
    );
  });

  test("update_saved_meal food_ref-only is refused when the saved meal has items", async () => {
    const backend = savedMealBackend(itemizedSavedMeal());
    let result;
    try {
      result = await callTool(
        "update_saved_meal",
        {
          saved_meal_id: "saved-1",
          food_ref: { source: "ifct", id: "ifct-atta", amount_g: 40 },
        },
        ctx(backend.client),
      );
    } catch (err) {
      if (err instanceof NotImplementedError) throw err;
      result = { isError: true, text: String(err) };
    }
    assert.equal(result.isError, true);
    assert.equal(
      backend.calls.filter((call) => call.method === "PATCH").length,
      0,
    );
  });

  test("update_saved_meal rename-only keeps itemized meal items and omits meal totals", async () => {
    const backend = savedMealBackend(itemizedSavedMeal());
    const result = await callTool(
      "update_saved_meal",
      { saved_meal_id: "saved-1", name: "Poha bowl" },
      ctx(backend.client),
    );
    assert.equal(result.isError ?? false, false);
    const patch = backend.calls.find((call) => call.method === "PATCH");
    assert.ok(patch);
    const body = patch!.body as Record<string, unknown>;
    assert.equal(body.name, "Poha bowl");
    assert.ok(Array.isArray(body.items));
    assert.equal((body.items as unknown[]).length, 1);
    assert.equal((body.items as Array<{ name: string }>)[0]?.name, "poha");
    assert.equal(body.calories, undefined);
    assert.equal(body.protein_g, undefined);
    assert.equal(body.carbs_g, undefined);
    assert.equal(body.fat_g, undefined);
    assert.equal(body.food_ref, undefined);
  });

  test("update_saved_meal replacement items omit meal-level totals", async () => {
    const backend = savedMealBackend(itemizedSavedMeal());
    const result = await callTool(
      "update_saved_meal",
      {
        saved_meal_id: "saved-1",
        items: [
          {
            name: "upma",
            amount: 150,
            unit: "g",
            calories: 220,
            protein_g: 6,
            carbs_g: 40,
            fat_g: 4,
          },
        ],
        calories: 220,
        protein_g: 6,
        carbs_g: 40,
        fat_g: 4,
      },
      ctx(backend.client),
    );
    assert.equal(result.isError ?? false, false);
    const patch = backend.calls.find((call) => call.method === "PATCH");
    assert.ok(patch);
    const body = patch!.body as Record<string, unknown>;
    assert.ok(Array.isArray(body.items));
    assert.equal((body.items as Array<{ name: string }>)[0]?.name, "upma");
    assert.equal(body.calories, undefined);
    assert.equal(body.protein_g, undefined);
    assert.equal(body.carbs_g, undefined);
    assert.equal(body.fat_g, undefined);
    assert.equal(body.food_ref, undefined);
  });

  test("update_saved_meal calories-only keeps unspecified macros on a totals-only meal", async () => {
    const backend = savedMealBackend();
    const result = await callTool(
      "update_saved_meal",
      { saved_meal_id: "saved-1", calories: 220 },
      ctx(backend.client),
    );
    assert.equal(result.isError ?? false, false);
    const patch = backend.calls.find((call) => call.method === "PATCH");
    assert.ok(patch);
    const body = patch!.body as Record<string, unknown>;
    assert.equal(body.calories, 220);
    assert.equal(body.protein_g, 8);
    assert.equal(body.carbs_g, 50);
    assert.equal(body.fat_g, 6);
    assert.equal(body.items, undefined);
  });

  test("update_saved_meal refuses a missing saved meal without a write", async () => {
    const backend = savedMealBackend();
    let result;
    try {
      result = await callTool(
        "update_saved_meal",
        { saved_meal_id: "missing", name: "Poha bowl" },
        ctx(backend.client),
      );
    } catch (err) {
      if (err instanceof NotImplementedError) throw err;
      result = { isError: true, text: String(err) };
    }
    assert.equal(result.isError, true);
    assert.equal(
      backend.calls.filter((call) => call.method === "PATCH").length,
      0,
    );
  });

  test("dot-segment path ids are refused before any backend call", async () => {
    const backend = recordingBackend();
    const cases: Array<[string, Record<string, unknown>]> = [
      ["delete_meal", { meal_id: "." }],
      ["delete_meal", { meal_id: ".." }],
      ["confirm_planned_meal", { planned_meal_id: ".." }],
      ["confirm_planned_meal", { planned_meal_id: "." }],
      ["update_meal", { meal_id: "..", description: "rice" }],
      ["delete_saved_meal", { saved_meal_id: ".." }],
      ["update_saved_meal", { saved_meal_id: "..", name: "Poha" }],
      ["update_planned_meal", { planned_meal_id: ".", description: "dal" }],
      ["delete_planned_meal", { planned_meal_id: ".." }],
      ["lookup_barcode", { barcode: ".." }],
      ["get_food_macros", { food_id: ".." }],
      ["delete_water", { water_id: ".." }],
      ["update_weight", { weight_id: "..", value: 70 }],
      ["delete_weight", { weight_id: ".." }],
      ["update_body_measurement", { measurement_id: "..", value: 80 }],
      ["delete_body_measurement", { measurement_id: ".." }],
      ["delete_active_calories", { activity_id: ".." }],
      ["delete_sleep", { sleep_id: ".." }],
    ];
    for (const [name, args] of cases) {
      let result;
      try {
        result = await callTool(name, args, ctx(backend.client));
      } catch (err) {
        if (err instanceof NotImplementedError) throw err;
        result = { isError: true, text: String(err) };
      }
      assert.equal(result.isError, true, `${name} ${JSON.stringify(args)}`);
    }
    assert.equal(backend.calls.length, 0);

    await callTool("delete_meal", { meal_id: "meal-1" }, ctx(backend.client));
    await callTool(
      "confirm_planned_meal",
      { planned_meal_id: "plan-1", logged_at: "2026-03-16T12:00:00Z" },
      ctx(backend.client),
    );
    assert.equal(backend.calls.length, 2);
    assert.equal(backend.calls[0].method, "DELETE");
    assert.equal(backend.calls[0].path, "/v1/meals/meal-1");
    assert.equal(backend.calls[1].method, "POST");
    assert.equal(backend.calls[1].path, "/v1/plans/plan-1/confirm");
  });
});

function payloadBackend(payload: unknown) {
  const calls: Array<{ userId: string; method: string; path: string; body?: unknown }> = [];
  const fetchImpl: typeof fetch = async (input, init) => {
    const url = new URL(String(input));
    calls.push({
      userId: new Headers(init?.headers).get("X-User-Id") ?? "",
      method: init?.method ?? "GET",
      path: url.pathname + url.search,
      body: init?.body ? JSON.parse(String(init.body)) : undefined,
    });
    return new Response(JSON.stringify(payload), {
      status: 200,
      headers: { "content-type": "application/json" },
    });
  };
  return {
    calls,
    client: new NutritiondClient("http://127.0.0.1:8081", "s3cret", fetchImpl),
  };
}

function itemizedSavedMeal(): Record<string, unknown> {
  return {
    id: "saved-1",
    user_id: "user-a",
    name: "Poha",
    description: "poha",
    meal_type: "breakfast",
    food_ref: { source: "ifct", id: "ifct-poha", amount_g: 150 },
    nutrients: { calories: 300, protein_g: 8, carbs_g: 50, fat_g: 6 },
    items: [
      {
        name: "poha",
        amount: 150,
        unit: "g",
        calories: 300,
        protein_g: 8,
        carbs_g: 50,
        fat_g: 6,
      },
    ],
  };
}

function savedMealBackend(stored: Record<string, unknown> = {
  id: "saved-1",
  user_id: "user-a",
  name: "Poha",
  meal_type: "breakfast",
  nutrients: { calories: 300, protein_g: 8, carbs_g: 50, fat_g: 6 },
  items: [],
}) {
  const calls: Array<{ userId: string; method: string; path: string; body?: unknown }> = [];
  const fetchImpl: typeof fetch = async (input, init) => {
    const url = new URL(String(input));
    const method = init?.method ?? "GET";
    calls.push({
      userId: new Headers(init?.headers).get("X-User-Id") ?? "",
      method,
      path: url.pathname + url.search,
      body: init?.body ? JSON.parse(String(init.body)) : undefined,
    });
    const payload = method === "GET" ? [stored] : { ...stored, ...(init?.body ? JSON.parse(String(init.body)) : {}) };
    return new Response(JSON.stringify(payload), {
      status: 200,
      headers: { "content-type": "application/json" },
    });
  };
  return {
    calls,
    client: new NutritiondClient("http://127.0.0.1:8081", "s3cret", fetchImpl),
  };
}

describe("formatters", () => {
  test("alcohol is hidden when tracking is off", () => {
    const meal = {
      id: "meal-1",
      description: "beer",
      calories: 150,
      alcohol_g: 14,
      fiber_g: null,
    };
    const hidden = formatMeal(meal, { alcoholTracking: false });
    const shown = formatMeal(meal, { alcoholTracking: true });
    assert.equal(hidden.includes("14"), false);
    assert.equal(shown.includes("14"), true);
  });

  test("a missing nutrient is described as not recorded, never as zero", () => {
    const note = missingNutrientNote("fiber_g");
    assert.match(note, /not recorded/i);
    assert.equal(note.includes("0"), false);

    const text = formatMeal(
      {
        id: "meal-1",
        description: "rice",
        calories: 200,
        alcohol_g: null,
        fiber_g: null,
      },
      { alcoholTracking: false },
    );
    assert.match(text, /not recorded/i);
  });
});
