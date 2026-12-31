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
});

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
