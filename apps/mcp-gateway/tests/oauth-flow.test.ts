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

  test("a failed PKCE check does not burn the authorization code", async () => {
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
    const failed = await app.handle({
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
    assert.notEqual(failed.status, 200);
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
  });

  test("replaying a used authorization code revokes the tokens it issued", async () => {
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
    const tokenBody = new URLSearchParams({
      grant_type: "authorization_code",
      code: code!,
      redirect_uri: CALLBACK,
      client_id: clientId,
      code_verifier: VERIFIER,
    }).toString();
    const token = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: tokenBody,
    });
    assert.equal(token.status, 200);
    const issued = token.body as { access_token: string; refresh_token: string };
    const replay = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: tokenBody,
    });
    assert.notEqual(replay.status, 200);
    const stored = app.stored();
    assert.equal(stored.accessTokenHashes.includes(hashSecret(issued.access_token)), false);
    assert.equal(stored.refreshTokenHashes.includes(hashSecret(issued.refresh_token)), false);
  });

  test("a public client may refresh with the refresh token alone", async () => {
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
    const issued = token.body as { refresh_token: string };
    const refreshed = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "refresh_token",
        refresh_token: issued.refresh_token,
      }).toString(),
    });
    assert.equal(refreshed.status, 200);
    assert.ok((refreshed.body as { access_token: string }).access_token);
  });

  test("a confidential client must authenticate and match client_id to refresh", async () => {
    const app = oauth();
    const created = await app.handle({
      method: "POST",
      url: `${BASE}/register`,
      headers: { "content-type": "application/json" },
      body: {
        redirect_uris: [CALLBACK],
        token_endpoint_auth_method: "client_secret_post",
      },
    });
    const registered = created.body as { client_id: string; client_secret: string };
    const page = await app.handle({
      method: "GET",
      url: authorizeUrl(registered.client_id),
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
    const token = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "authorization_code",
        code: code!,
        redirect_uri: CALLBACK,
        client_id: registered.client_id,
        client_secret: registered.client_secret,
        code_verifier: VERIFIER,
      }).toString(),
    });
    assert.equal(token.status, 200);
    const issued = token.body as { refresh_token: string };

    const missingSecret = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "refresh_token",
        refresh_token: issued.refresh_token,
        client_id: registered.client_id,
      }).toString(),
    });
    assert.equal(missingSecret.status, 401);

    const other = await app.handle({
      method: "POST",
      url: `${BASE}/register`,
      headers: { "content-type": "application/json" },
      body: {
        redirect_uris: [CALLBACK],
        token_endpoint_auth_method: "client_secret_post",
      },
    });
    const otherClient = other.body as { client_id: string; client_secret: string };
    const mismatched = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "refresh_token",
        refresh_token: issued.refresh_token,
        client_id: otherClient.client_id,
        client_secret: otherClient.client_secret,
      }).toString(),
    });
    assert.notEqual(mismatched.status, 200);

    const refreshed = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "refresh_token",
        refresh_token: issued.refresh_token,
        client_id: registered.client_id,
        client_secret: registered.client_secret,
      }).toString(),
    });
    assert.equal(refreshed.status, 200);
  });

  test("replaying a rotated refresh token revokes descendant tokens", async () => {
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
    const first = token.body as { access_token: string; refresh_token: string };
    const refreshed = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "refresh_token",
        refresh_token: first.refresh_token,
      }).toString(),
    });
    assert.equal(refreshed.status, 200);
    const second = refreshed.body as { access_token: string; refresh_token: string };
    const replay = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "refresh_token",
        refresh_token: first.refresh_token,
      }).toString(),
    });
    assert.notEqual(replay.status, 200);
    const stored = app.stored();
    assert.equal(stored.accessTokenHashes.includes(hashSecret(first.access_token)), false);
    assert.equal(stored.accessTokenHashes.includes(hashSecret(second.access_token)), false);
    assert.equal(stored.refreshTokenHashes.includes(hashSecret(second.refresh_token)), false);
  });

  test("client_secret_basic reads Authorization and client_secret_post reads the form body", async () => {
    const app = oauth();
    const basicCreated = await app.handle({
      method: "POST",
      url: `${BASE}/register`,
      headers: { "content-type": "application/json" },
      body: {
        redirect_uris: [CALLBACK],
        token_endpoint_auth_method: "client_secret_basic",
      },
    });
    const basicClient = basicCreated.body as { client_id: string; client_secret: string };
    const basicPage = await app.handle({
      method: "GET",
      url: authorizeUrl(basicClient.client_id),
      headers: {},
    });
    const basicApprove = await app.handle({
      method: "POST",
      url: `${BASE}/approve`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        session_id: sessionIdFrom(basicPage.body),
        email: "a@example.com",
        password: "pw",
        action: "approve",
      }).toString(),
    });
    const basicCode = new URL(header(basicApprove.headers, "location") ?? "", BASE).searchParams.get("code");
    const basicHeader = `Basic ${Buffer.from(`${basicClient.client_id}:${basicClient.client_secret}`).toString("base64")}`;
    const fromBody = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "authorization_code",
        code: basicCode!,
        redirect_uri: CALLBACK,
        client_id: basicClient.client_id,
        client_secret: basicClient.client_secret,
        code_verifier: VERIFIER,
      }).toString(),
    });
    assert.equal(fromBody.status, 401);
    const fromBasic = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: {
        "content-type": "application/x-www-form-urlencoded",
        authorization: basicHeader,
      },
      body: new URLSearchParams({
        grant_type: "authorization_code",
        code: basicCode!,
        redirect_uri: CALLBACK,
        code_verifier: VERIFIER,
      }).toString(),
    });
    assert.equal(fromBasic.status, 200);

    const postCreated = await app.handle({
      method: "POST",
      url: `${BASE}/register`,
      headers: { "content-type": "application/json" },
      body: {
        redirect_uris: [CALLBACK],
        token_endpoint_auth_method: "client_secret_post",
      },
    });
    const postClient = postCreated.body as { client_id: string; client_secret: string };
    const postPage = await app.handle({
      method: "GET",
      url: authorizeUrl(postClient.client_id),
      headers: {},
    });
    const postApprove = await app.handle({
      method: "POST",
      url: `${BASE}/approve`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        session_id: sessionIdFrom(postPage.body),
        email: "a@example.com",
        password: "pw",
        action: "approve",
      }).toString(),
    });
    const postCode = new URL(header(postApprove.headers, "location") ?? "", BASE).searchParams.get("code");
    const postFromBasic = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: {
        "content-type": "application/x-www-form-urlencoded",
        authorization: `Basic ${Buffer.from(`${postClient.client_id}:${postClient.client_secret}`).toString("base64")}`,
      },
      body: new URLSearchParams({
        grant_type: "authorization_code",
        code: postCode!,
        redirect_uri: CALLBACK,
        client_id: postClient.client_id,
        code_verifier: VERIFIER,
      }).toString(),
    });
    assert.equal(postFromBasic.status, 401);
    const postFromBody = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        grant_type: "authorization_code",
        code: postCode!,
        redirect_uri: CALLBACK,
        client_id: postClient.client_id,
        client_secret: postClient.client_secret,
        code_verifier: VERIFIER,
      }).toString(),
    });
    assert.equal(postFromBody.status, 200);
  });

  test("overlapping approve requests mint only one authorization code", async () => {
    let release!: () => void;
    const gate = new Promise<void>((resolve) => {
      release = resolve;
    });
    let started = 0;
    const app = createOAuthApp({
      baseUrl: BASE,
      signIn: async (email, password) => {
        started += 1;
        await gate;
        return email === "a@example.com" && password === "pw" ? "user-a" : null;
      },
    });
    const created = await register(app);
    const clientId = (created.body as { client_id: string }).client_id;
    const page = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId),
      headers: {},
    });
    const sessionId = sessionIdFrom(page.body);
    const body = new URLSearchParams({
      session_id: sessionId,
      email: "a@example.com",
      password: "pw",
      action: "approve",
    }).toString();
    const first = app.handle({
      method: "POST",
      url: `${BASE}/approve`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body,
    });
    while (started === 0) await Promise.resolve();
    const secondResult = await app.handle({
      method: "POST",
      url: `${BASE}/approve`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body,
    });
    assert.notEqual(secondResult.status, 302);
    release();
    const firstResult = await first;
    assert.equal(firstResult.status, 302);
    assert.equal(started, 1);
    assert.equal(app.stored().authCodeHashes.length, 1);
  });

  test("replaying a consumed authorization code after expiry revokes the tokens it issued", async () => {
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
    const tokenBody = new URLSearchParams({
      grant_type: "authorization_code",
      code: code!,
      redirect_uri: CALLBACK,
      client_id: clientId,
      code_verifier: VERIFIER,
    }).toString();
    const token = await app.handle({
      method: "POST",
      url: `${BASE}/token`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: tokenBody,
    });
    assert.equal(token.status, 200);
    const issued = token.body as { access_token: string; refresh_token: string };
    const realNow = Date.now.bind(Date);
    try {
      Date.now = () => realNow() + 10 * 60 * 1000 + 1;
      const replay = await app.handle({
        method: "POST",
        url: `${BASE}/token`,
        headers: { "content-type": "application/x-www-form-urlencoded" },
        body: tokenBody,
      });
      assert.notEqual(replay.status, 200);
      assert.equal((replay.body as { error?: string }).error, "invalid_grant");
    } finally {
      Date.now = realNow;
    }
    const stored = app.stored();
    assert.equal(stored.accessTokenHashes.includes(hashSecret(issued.access_token)), false);
    assert.equal(stored.refreshTokenHashes.includes(hashSecret(issued.refresh_token)), false);
  });

  test("an expired unused authorization code returns invalid_grant and issues no tokens", async () => {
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
    const realNow = Date.now.bind(Date);
    try {
      Date.now = () => realNow() + 10 * 60 * 1000 + 1;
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
      assert.notEqual(token.status, 200);
      assert.equal((token.body as { error?: string }).error, "invalid_grant");
    } finally {
      Date.now = realNow;
    }
    assert.equal(app.stored().accessTokenHashes.length, 0);
    assert.equal(app.stored().refreshTokenHashes.length, 0);
  });

  test("a wrong password restores the login session and re-shows the form", async () => {
    const app = oauth();
    const created = await register(app);
    const clientId = (created.body as { client_id: string }).client_id;
    const page = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId),
      headers: {},
    });
    const sessionId = sessionIdFrom(page.body);
    const failed = await app.handle({
      method: "POST",
      url: `${BASE}/approve`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        session_id: sessionId,
        email: "a@example.com",
        password: "wrong",
        action: "approve",
      }).toString(),
    });
    assert.equal(failed.status, 400);
    assert.match(typeof failed.body === "string" ? failed.body : "", /Sign-in failed/);
    assert.equal(sessionIdFrom(failed.body), sessionId);
    const retry = await app.handle({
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
    assert.equal(retry.status, 302);
    assert.equal(app.stored().authCodeHashes.length, 1);
  });

  test("a thrown signIn restores the login session and handle resolves", async () => {
    let attempts = 0;
    const app = createOAuthApp({
      baseUrl: BASE,
      signIn: async (email, password) => {
        attempts += 1;
        if (attempts === 1) throw new Error("identity provider unavailable");
        return email === "a@example.com" && password === "pw" ? "user-a" : null;
      },
    });
    const created = await register(app);
    const clientId = (created.body as { client_id: string }).client_id;
    const page = await app.handle({
      method: "GET",
      url: authorizeUrl(clientId),
      headers: {},
    });
    const sessionId = sessionIdFrom(page.body);
    const body = new URLSearchParams({
      session_id: sessionId,
      email: "a@example.com",
      password: "pw",
      action: "approve",
    }).toString();
    let thrown;
    try {
      thrown = await app.handle({
        method: "POST",
        url: `${BASE}/approve`,
        headers: { "content-type": "application/x-www-form-urlencoded" },
        body,
      });
    } catch (err) {
      assert.fail(`handle() must resolve, threw ${err instanceof Error ? err.message : String(err)}`);
    }
    assert.ok(thrown);
    assert.notEqual(thrown.status, 302);
    const retry = await app.handle({
      method: "POST",
      url: `${BASE}/approve`,
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body,
    });
    assert.notEqual((retry.body as { error?: string } | null)?.error, "session_expired");
    assert.equal(retry.status, 302);
    assert.equal(app.stored().authCodeHashes.length, 1);
  });
});
