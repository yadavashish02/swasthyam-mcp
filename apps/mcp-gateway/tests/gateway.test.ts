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
    assert.deepEqual(seen, ["user-a"]);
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
});
