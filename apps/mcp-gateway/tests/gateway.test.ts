import assert from "node:assert/strict";
import { describe, test } from "node:test";
import { NutritiondClient } from "../src/backend.js";
import { createGateway } from "../src/gateway.js";

function header(headers: Record<string, string>, name: string): string | undefined {
  const found = Object.entries(headers).find(([key]) => key.toLowerCase() === name.toLowerCase());
  return found?.[1];
}

function gateway(
  lookup: "valid" | "invalid" | "unavailable",
  fetchImpl?: typeof fetch,
) {
  const backend = new NutritiondClient(
    "http://127.0.0.1:8081",
    "s3cret",
    fetchImpl ??
      (async () => {
        return new Response("{}", { status: 200 });
      }),
  );
  return createGateway({
    baseUrl: "https://swasthyam.example",
    backend,
    lookupToken: async () => {
      if (lookup === "valid") return { status: "valid", userId: "user-a" };
      if (lookup === "unavailable") return { status: "unavailable" };
      return { status: "invalid" };
    },
  });
}

describe("MCP gateway", () => {
  test("unauthenticated /mcp is 401 and points at resource metadata", async () => {
    const app = gateway("invalid");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: { "content-type": "application/json" },
      body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
    });
    assert.equal(res.status, 401);
    assert.match(header(res.headers, "www-authenticate") ?? "", /resource_metadata/);
  });

  test("an invalid bearer token is 401, not a silent anonymous session", async () => {
    const app = gateway("invalid");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer bad-token",
        "content-type": "application/json",
      },
      body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
    });
    assert.equal(res.status, 401);
    assert.match(header(res.headers, "www-authenticate") ?? "", /resource_metadata/);
  });

  test("a token-store outage is 503, never 401", async () => {
    const app = gateway("unavailable");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
    });
    assert.equal(res.status, 503);
    assert.ok(header(res.headers, "retry-after"));
    assert.equal(header(res.headers, "www-authenticate"), undefined);
  });

  test("unknown or empty ?tools= is 400", async () => {
    const app = gateway("valid");
    for (const query of ["tools=meals,photos", "tools=", "tools=,"]) {
      const res = await app.handle({
        method: "POST",
        url: `https://swasthyam.example/mcp?${query}`,
        headers: {
          authorization: "Bearer tok",
          "content-type": "application/json",
        },
        body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
      });
      assert.equal(res.status, 400, query);
    }
  });

  test("repeated ?tools= values include every known group and refuse any unknown group", async () => {
    const app = gateway("valid");
    const list = async (query: string) =>
      app.handle({
        method: "POST",
        url: `https://swasthyam.example/mcp?${query}`,
        headers: {
          authorization: "Bearer tok",
          "content-type": "application/json",
        },
        body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
      });

    const both = await list("tools=meals&tools=water");
    assert.equal(both.status, 200);
    const bothNames = (
      both.body as { result: { tools: Array<{ name: string }> } }
    ).result.tools.map((t) => t.name);
    assert.ok(bothNames.includes("log_meal"));
    assert.ok(bothNames.includes("log_water"));
    assert.ok(!bothNames.includes("log_weight"));

    for (const query of ["tools=meals&tools=photos", "tools=photos&tools=meals"]) {
      const res = await list(query);
      assert.equal(res.status, 400, query);
    }
  });

  test("tools/list with ?tools=meals returns core tools plus meals", async () => {
    const app = gateway("valid");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp?tools=meals",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
    });
    assert.equal(res.status, 200);
    const body = res.body as { result: { tools: Array<{ name: string }> } };
    const names = body.result.tools.map((t) => t.name);
    assert.ok(names.includes("get_current_time"));
    assert.ok(names.includes("log_meal"));
    assert.ok(!names.includes("log_water"));
  });

  test("a tool outside the chosen groups cannot be called", async () => {
    const calls: string[] = [];
    const app = gateway("valid", async (input) => {
      calls.push(String(input));
      return new Response("{}", { status: 200 });
    });
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp?tools=water",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: {
        jsonrpc: "2.0",
        id: 1,
        method: "tools/call",
        params: { name: "delete_account", arguments: { confirm: true } },
      },
    });
    const body = res.body as { error?: unknown; result?: { isError?: boolean } };
    assert.ok(res.status !== 200 || body.error || body.result?.isError);
    assert.equal(calls.length, 0);
  });

  test("tools/call uses the token user, never a user_id in the arguments", async () => {
    const seen: string[] = [];
    const app = gateway("valid", async (_input, init) => {
      seen.push(new Headers(init?.headers).get("X-User-Id") ?? "");
      return new Response(
        JSON.stringify({
          id: "meal-1",
          description: "dal",
          calories: 100,
          protein_g: 5,
          carbs_g: 10,
          fat_g: 2,
        }),
        { status: 200, headers: { "content-type": "application/json" } },
      );
    });
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: {
        jsonrpc: "2.0",
        id: 1,
        method: "tools/call",
        params: {
          name: "log_meal",
          arguments: {
            description: "dal",
            calories: 100,
            protein_g: 5,
            carbs_g: 10,
            fat_g: 2,
            user_id: "attacker",
          },
        },
      },
    });
    assert.equal(res.status, 200);
    assert.ok(seen.length >= 1);
    assert.ok(seen.every((id) => id === "user-a"));
  });

  test("discovery documents are served without a bearer token", async () => {
    const app = gateway("invalid");
    const res = await app.handle({
      method: "GET",
      url: "https://swasthyam.example/.well-known/oauth-authorization-server",
      headers: {},
    });
    assert.equal(res.status, 200);
    const body = res.body as { issuer: string; code_challenge_methods_supported: string[] };
    assert.equal(body.issuer, "https://swasthyam.example");
    assert.deepEqual(body.code_challenge_methods_supported, ["S256"]);
  });

  test("path-aware discovery aliases name /mcp and are not swallowed by auth", async () => {
    const app = gateway("invalid");
    const protectedResource = await app.handle({
      method: "GET",
      url: "https://swasthyam.example/.well-known/oauth-protected-resource/mcp",
      headers: {},
    });
    assert.equal(protectedResource.status, 200);
    assert.equal(
      (protectedResource.body as { resource: string }).resource,
      "https://swasthyam.example/mcp",
    );

    for (const path of [
      "/mcp/.well-known/oauth-protected-resource",
      "/mcp/.well-known/oauth-authorization-server",
      "/.well-known/oauth-authorization-server/mcp",
    ]) {
      const res = await app.handle({
        method: "GET",
        url: `https://swasthyam.example${path}`,
        headers: {},
      });
      assert.equal(res.status, 200, path);
    }
  });

  test("ping returns a JSON-RPC result", async () => {
    const app = gateway("valid");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: { jsonrpc: "2.0", id: 7, method: "ping" },
    });
    assert.equal(res.status, 200);
    const body = res.body as { id: number; result: unknown; error?: unknown };
    assert.equal(body.id, 7);
    assert.deepEqual(body.result, {});
    assert.equal(body.error, undefined);
  });

  test("notifications/initialized and other notifications return 202 with an empty body", async () => {
    const app = gateway("valid");
    for (const method of ["notifications/initialized", "notifications/cancelled"]) {
      const res = await app.handle({
        method: "POST",
        url: "https://swasthyam.example/mcp",
        headers: {
          authorization: "Bearer tok",
          "content-type": "application/json",
        },
        body: { jsonrpc: "2.0", method },
      });
      assert.equal(res.status, 202, method);
      assert.equal(res.body, null, method);
    }
  });

  test("tools/list publishes JSON Schema with the fields callTool parses", async () => {
    const app = gateway("valid");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
    });
    assert.equal(res.status, 200);
    const tools = (res.body as { result: { tools: Array<{ name: string; inputSchema: Record<string, unknown> }> } })
      .result.tools;
    const logMeal = tools.find((tool) => tool.name === "log_meal");
    const updatePlan = tools.find((tool) => tool.name === "update_planned_meal");
    const updateSaved = tools.find((tool) => tool.name === "update_saved_meal");
    const deleteSaved = tools.find((tool) => tool.name === "delete_saved_meal");
    const deleteAccount = tools.find((tool) => tool.name === "delete_account");
    assert.ok(logMeal);
    assert.ok(updatePlan);
    assert.ok(updateSaved);
    assert.ok(deleteSaved);
    assert.ok(deleteAccount);
    assert.equal(logMeal!.inputSchema.type, "object");
    assert.ok(((logMeal!.inputSchema.required as string[]) ?? []).includes("description"));
    assert.ok("calories" in ((logMeal!.inputSchema.properties as Record<string, unknown>) ?? {}));
    assert.ok(logMeal!.inputSchema.oneOf);
    assert.equal(logMeal!.inputSchema.anyOf, undefined);
    assert.ok(logMeal!.inputSchema.not);
    const planProps = (updatePlan!.inputSchema.properties as Record<string, unknown>) ?? {};
    for (const field of ["description", "planned_for", "meal_type", "notes", "planned_meal_id"]) {
      assert.ok(field in planProps, field);
    }
    assert.ok(((deleteAccount!.inputSchema.required as string[]) ?? []).includes("confirm"));
    const savedUpdateProps = (updateSaved!.inputSchema.properties as Record<string, unknown>) ?? {};
    for (const field of ["saved_meal_id", "id", "name", "description", "items", "calories", "protein_g"]) {
      assert.ok(field in savedUpdateProps, field);
    }
    const savedDeleteProps = (deleteSaved!.inputSchema.properties as Record<string, unknown>) ?? {};
    assert.ok("saved_meal_id" in savedDeleteProps);
    assert.equal("calories" in savedDeleteProps, false);
    assert.equal("items" in savedDeleteProps, false);
  });

  test("tools/call loads alcohol_tracking from the profile before formatting", async () => {
    const meal = {
      id: "meal-1",
      description: "beer",
      calories: 150,
      fiber_g: null,
      alcohol_g: 14,
    };
    const makeApp = (alcoholTracking: boolean) =>
      gateway("valid", async (input) => {
        const url = new URL(String(input));
        if (url.pathname === "/v1/profile") {
          return new Response(JSON.stringify({ alcohol_tracking: alcoholTracking }), {
            status: 200,
            headers: { "content-type": "application/json" },
          });
        }
        return new Response(JSON.stringify(meal), {
          status: 200,
          headers: { "content-type": "application/json" },
        });
      });

    const hidden = await makeApp(false).handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: {
        jsonrpc: "2.0",
        id: 1,
        method: "tools/call",
        params: { name: "get_meals_today", arguments: {} },
      },
    });
    const hiddenBody = hidden.body as {
      result: { content: Array<{ text: string }>; structuredContent: { alcohol_g?: unknown } };
    };
    assert.equal(hiddenBody.result.content[0].text.includes("14"), false);
    assert.equal(hiddenBody.result.structuredContent.alcohol_g, undefined);

    const shown = await makeApp(true).handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: {
        jsonrpc: "2.0",
        id: 1,
        method: "tools/call",
        params: { name: "get_meals_today", arguments: {} },
      },
    });
    const shownBody = shown.body as {
      result: { content: Array<{ text: string }>; structuredContent: { alcohol_g?: unknown } };
    };
    assert.equal(shownBody.result.content[0].text.includes("14"), true);
    assert.equal(shownBody.result.structuredContent.alcohol_g, 14);
  });

  test("a failed profile read fails tools/call instead of hiding alcohol", async () => {
    const meal = {
      id: "meal-1",
      description: "beer",
      calories: 150,
      fiber_g: null,
      alcohol_g: 14,
    };
    const app = gateway("valid", async (input) => {
      const url = new URL(String(input));
      if (url.pathname === "/v1/profile") {
        return new Response(JSON.stringify({ error: "profile unavailable" }), {
          status: 500,
          headers: { "content-type": "application/json" },
        });
      }
      return new Response(JSON.stringify(meal), {
        status: 200,
        headers: { "content-type": "application/json" },
      });
    });
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: {
        jsonrpc: "2.0",
        id: 1,
        method: "tools/call",
        params: { name: "get_meals_today", arguments: {} },
      },
    });
    const body = res.body as {
      id?: unknown;
      error?: unknown;
      result?: {
        isError?: boolean;
        content?: Array<{ text: string }>;
        structuredContent?: { alcohol_g?: unknown; description?: unknown };
      };
    };
    assert.equal(body.id, 1);
    const failed = res.status !== 200 || !!body.error || body.result?.isError === true;
    assert.equal(failed, true);
    const text = body.result?.content?.[0]?.text ?? "";
    const hidAlcohol =
      body.result?.isError !== true &&
      !body.error &&
      res.status === 200 &&
      body.result?.structuredContent?.description === "beer" &&
      body.result?.structuredContent?.alcohol_g === undefined &&
      !text.includes("14");
    assert.equal(hidAlcohol, false);
  });

  test("a token-store outage echoes the JSON-RPC id and stays 503", async () => {
    const app = gateway("unavailable");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
    });
    assert.equal(res.status, 503);
    assert.ok(header(res.headers, "retry-after"));
    assert.equal(header(res.headers, "www-authenticate"), undefined);
    assert.equal((res.body as { id?: unknown }).id, 1);
  });

  test("a token-store outage without a request id keeps JSON-RPC id null", async () => {
    const app = gateway("unavailable");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: { jsonrpc: "2.0", method: "notifications/initialized" },
    });
    assert.equal(res.status, 503);
    assert.equal((res.body as { id?: unknown }).id, null);
  });

  test("a bad ?tools= request echoes the JSON-RPC id", async () => {
    const app = gateway("valid");
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp?tools=meals,photos",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: { jsonrpc: "2.0", id: 1, method: "tools/list" },
    });
    assert.equal(res.status, 400);
    assert.equal((res.body as { id?: unknown }).id, 1);
  });

  test("export_all_data keeps alcohol when the profile loads with tracking off", async () => {
    const exported = {
      meals: [{ id: "meal-1", description: "beer", calories: 150, alcohol_g: 14 }],
      saved_meals: [],
    };
    const app = gateway("valid", async (input) => {
      const url = new URL(String(input));
      if (url.pathname === "/v1/profile") {
        return new Response(JSON.stringify({ alcohol_tracking: false }), {
          status: 200,
          headers: { "content-type": "application/json" },
        });
      }
      return new Response(JSON.stringify(exported), {
        status: 200,
        headers: { "content-type": "application/json" },
      });
    });
    const res = await app.handle({
      method: "POST",
      url: "https://swasthyam.example/mcp",
      headers: {
        authorization: "Bearer tok",
        "content-type": "application/json",
      },
      body: {
        jsonrpc: "2.0",
        id: 1,
        method: "tools/call",
        params: { name: "export_all_data", arguments: {} },
      },
    });
    assert.equal(res.status, 200);
    const body = res.body as {
      result: { isError?: boolean; content: Array<{ text: string }>; structuredContent: { meals: Array<{ alcohol_g?: unknown }> } };
    };
    assert.equal(body.result.isError, false);
    assert.equal(body.result.content[0].text.includes("alcohol_g"), true);
    assert.equal(body.result.structuredContent.meals[0]?.alcohol_g, 14);
  });
});
