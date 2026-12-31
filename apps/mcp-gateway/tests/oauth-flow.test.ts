import assert from "node:assert/strict";
import { describe, test } from "node:test";
import { createOAuthApp } from "../src/oauth.js";
import { pkceS256 } from "../src/oauth-validate.js";
import { hashSecret } from "../src/token-hash.js";

const BASE = "https://swasthyam.example";
const CALLBACK = "https://claude.ai/api/mcp/auth_callback";
const VERIFIER = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
const CHALLENGE = "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM";

function oauth() {
  return createOAuthApp({
    baseUrl: BASE,
    signIn: async (email, password) =>
      email === "a@example.com" && password === "pw" ? "user-a" : null,
  });
}

function header(headers: Record<string, string>, name: string): string | undefined {
  const found = Object.entries(headers).find(([key]) => key.toLowerCase() === name.toLowerCase());
  return found?.[1];
}

function sessionIdFrom(body: unknown): string {
  const html = typeof body === "string" ? body : JSON.stringify(body);
  const match =
    html.match(/name="session_id"[^>]*value="([^"]+)"/) ??
    html.match(/value="([^"]+)"[^>]*name="session_id"/);
  assert.ok(match, "authorize page includes a session_id");
  return match[1];
}

async function register(app: ReturnType<typeof oauth>, redirect = CALLBACK) {
  return app.handle({
    method: "POST",
    url: `${BASE}/register`,
    headers: { "content-type": "application/json" },
    body: {
      redirect_uris: [redirect],
      token_endpoint_auth_method: "none",
    },
  });
}

function authorizeUrl(clientId: string, extra: Record<string, string | undefined> = {}) {
  const params = new URLSearchParams({
    response_type: "code",
    client_id: clientId,
    redirect_uri: CALLBACK,
    state: "xyz",
    code_challenge: CHALLENGE,
    code_challenge_method: "S256",
    ...Object.fromEntries(Object.entries(extra).filter(([, v]) => v !== undefined)),
  });
  for (const [key, value] of Object.entries(extra)) {
    if (value === undefined) params.delete(key);
  }
  return `${BASE}/authorize?${params.toString()}`;
}

describe("OAuth flow", () => {
  test("register refuses a dangerous redirect and stores only a secret hash", async () => {
    const app = oauth();
    const refused = await register(app, "javascript:alert(1)");
    assert.equal(refused.status, 400);

    const created = await app.handle({
      method: "POST",
      url: `${BASE}/register`,
      headers: { "content-type": "application/json" },
      body: {
        redirect_uris: [CALLBACK],
        token_endpoint_auth_method: "client_secret_post",
      },
    });
    assert.equal(created.status, 201);
    const body = created.body as { client_id: string; client_secret: string };
    assert.ok(body.client_id);
    assert.ok(body.client_secret);
    const stored = app.stored();
    assert.deepEqual(stored.clientSecretHashes, [hashSecret(body.client_secret)]);
    assert.equal(JSON.stringify(stored).includes(body.client_secret), false);
  });

  test("authorize requires PKCE S256 and a registered redirect", async () => {
    const app = oauth();
    const created = await register(app);
    assert.equal(created.status, 201);
    const clientId = (created.body as { client_id: string }).client_id;

    const missing = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId, { code_challenge: undefined }),
      headers: {},
    });
    assert.equal(missing.status, 302);
    const missingRedirect = new URL(header(missing.headers, "location") ?? "", BASE);
    assert.equal(missingRedirect.origin + missingRedirect.pathname, CALLBACK);
    assert.equal(missingRedirect.searchParams.get("error"), "invalid_request");
    assert.equal(missingRedirect.searchParams.get("code"), null);

    const plain = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId, { code_challenge_method: "plain" }),
      headers: {},
    });
    assert.equal(plain.status, 302);
    const plainRedirect = new URL(header(plain.headers, "location") ?? "", BASE);
    assert.equal(plainRedirect.origin + plainRedirect.pathname, CALLBACK);
    assert.equal(plainRedirect.searchParams.get("error"), "invalid_request");
    assert.equal(plainRedirect.searchParams.get("code"), null);

    const omitted = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId, { code_challenge_method: undefined }),
      headers: {},
    });
    assert.equal(omitted.status, 302);
    const omittedRedirect = new URL(header(omitted.headers, "location") ?? "", BASE);
    assert.equal(omittedRedirect.origin + omittedRedirect.pathname, CALLBACK);
    assert.equal(omittedRedirect.searchParams.get("error"), "invalid_request");
    assert.equal(omittedRedirect.searchParams.get("code"), null);

    const foreign = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId, { redirect_uri: "https://evil.example/cb" }),
      headers: {},
    });
    assert.notEqual(foreign.status, 200);
    const foreignLocation = header(foreign.headers, "location");
    if (foreignLocation) {
      const redirected = new URL(foreignLocation, BASE);
      assert.notEqual(redirected.hostname.toLowerCase(), "evil.example");
      assert.equal(redirected.username, "");
      assert.equal(redirected.password, "");
    }
  });

  test("a completed login issues tokens that are stored only as hashes", async () => {
    assert.equal(pkceS256(VERIFIER), CHALLENGE);
    const app = oauth();
    const created = await register(app);
    const clientId = (created.body as { client_id: string }).client_id;

    const page = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId),
      headers: {},
    });
    assert.equal(page.status, 200);
    const sessionId = sessionIdFrom(page.body);

    const approve = await app.handle({
      method: "POST",
      url: `${BASE}/approve`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        session_id: sessionId,
        email: "a@example.com",
        password: "pw",
        action: "approve",
      }).toString(),
    });
    assert.equal(approve.status, 302);
    const location = header(approve.headers, "location") ?? "";
    const redirected = new URL(location);
    assert.equal(redirected.origin + redirected.pathname, CALLBACK);
    const code = redirected.searchParams.get("code");
    assert.ok(code);

    const token = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "authorization_code",
        code: code!,
        redirect_uri: CALLBACK,
        client_id: clientId,
        code_verifier: VERIFIER,
      }).toString(),
    });
    assert.equal(token.status, 200);
    const issued = token.body as { access_token: string; refresh_token?: string };
    assert.ok(issued.access_token);

    const stored = app.stored();
    assert.ok(stored.authCodeHashes.includes(hashSecret(code!)));
    assert.ok(stored.accessTokenHashes.includes(hashSecret(issued.access_token)));
    const dumped = JSON.stringify(stored);
    assert.equal(dumped.includes(code!), false);
    assert.equal(dumped.includes(issued.access_token), false);
    if (issued.refresh_token) {
      assert.ok(stored.refreshTokenHashes.includes(hashSecret(issued.refresh_token)));
      assert.equal(dumped.includes(issued.refresh_token), false);
    }
  });

  test("a wrong PKCE verifier cannot redeem the code", async () => {
    const app = oauth();
    const created = await register(app);
    const clientId = (created.body as { client_id: string }).client_id;
    const page = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId),
      headers: {},
    });
    const approve = await app.handle({
      method: "POST",
      url: `${BASE}/approve`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        session_id: sessionIdFrom(page.body),
        email: "a@example.com",
        password: "pw",
        action: "approve",
      }).toString(),
    });
    const code = new URL(header(approve.headers, "location") ?? "", BASE).searchParams.get("code");
    assert.ok(code);
    const hashesBefore = app.stored().accessTokenHashes.length;
    const token = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "authorization_code",
        code: code!,
        redirect_uri: CALLBACK,
        client_id: clientId,
        code_verifier: "b".repeat(43),
      }).toString(),
    });
    assert.notEqual(token.status, 200);
    assert.equal(app.stored().accessTokenHashes.length, hashesBefore);
  });
});
