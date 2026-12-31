import assert from "node:assert/strict";
import { describe, test } from "node:test";
import { backendHeaders, NutritiondClient } from "../src/backend.js";
import { rejectCallerUserId, userIdFromAuth } from "../src/identity.js";
import { ToolError } from "../src/errors.js";
import { assertRefused } from "./helpers.js";

describe("internal identity", () => {
  test("user_id comes from the verified token", () => {
    assert.equal(userIdFromAuth({ userId: "user-a" }), "user-a");
    assertRefused(() => userIdFromAuth(null));
    assertRefused(() => userIdFromAuth({ userId: "" }));
  });

  test("tool arguments cannot supply or override user_id", () => {
    rejectCallerUserId({ description: "dal" });
    assert.throws(() => rejectCallerUserId({ user_id: "user-b" }), ToolError);
    assert.throws(() => rejectCallerUserId({ userId: "user-b" }), ToolError);
  });

  test("backend calls send X-User-Id and the shared secret", () => {
    const headers = backendHeaders("user-a", "s3cret");
    assert.equal(headers["X-User-Id"], "user-a");
    assert.equal(headers["X-Internal-Secret"], "s3cret");
  });

  test("NutritiondClient always scopes the call to the authenticated user", async () => {
    const seen: Array<{ url: string; headers: Record<string, string> }> = [];
    const fakeFetch: typeof fetch = async (input, init) => {
      seen.push({
        url: String(input),
        headers: Object.fromEntries(new Headers(init?.headers).entries()),
      });
      return new Response(JSON.stringify({ ok: true }), { status: 200 });
    };
    const client = new NutritiondClient("http://127.0.0.1:8081", "s3cret", fakeFetch);
    await client.call("user-a", "POST", "/v1/meals", { description: "dal" });
    assert.equal(seen.length, 1);
    assert.equal(seen[0].url, "http://127.0.0.1:8081/v1/meals");
    assert.equal(seen[0].headers["x-user-id"], "user-a");
    assert.equal(seen[0].headers["x-internal-secret"], "s3cret");
  });
});
