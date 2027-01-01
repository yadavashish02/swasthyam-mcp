import { randomUUID, timingSafeEqual } from "node:crypto";
import type { GatewayResponse } from "./gateway.js";
import {
  isValidCodeChallenge,
  parseRedirectUri,
  pkceMethodAllowed,
  redirectMatches,
  resourceAllowed,
  verifierMatchesChallenge,
} from "./oauth-validate.js";
import { issuerFor } from "./discovery.js";
import { hashSecret, newOpaqueToken } from "./token-hash.js";

export type OAuthSignIn = (email: string, password: string) => Promise<string | null>;

export type StoredOAuth = {
  clientSecretHashes: string[];
  authCodeHashes: string[];
  accessTokenHashes: string[];
  refreshTokenHashes: string[];
};

type OAuthRequest = {
  method: string;
  url: string;
  headers: Record<string, string>;
  body?: unknown;
};

type ClientRecord = {
  clientId: string;
  secretHash: string | null;
  authMethod: string;
  redirectUris: string[];
};

type SessionRecord = {
  clientId: string;
  redirectUri: string;
  state: string;
  codeChallenge: string;
  resource?: string;
  expiresAt: number;
};

type CodeRecord = {
  hash: string;
  clientId: string;
  userId: string;
  redirectUri: string;
  codeChallenge: string;
  resource?: string;
  expiresAt: number;
  consumed: boolean;
  familyId?: string;
};

type TokenRecord = {
  hash: string;
  userId: string;
  clientId: string | null;
  expiresAt: number;
  familyId: string;
};

type RotatedRefresh = {
  hash: string;
  familyId: string;
};

const SESSION_TTL_MS = 10 * 60 * 1000;
const CODE_TTL_MS = 10 * 60 * 1000;
const ACCESS_TTL_MS = 24 * 60 * 60 * 1000;
const REFRESH_TTL_MS = 90 * 24 * 60 * 60 * 1000;

function json(status: number, body: unknown, headers: Record<string, string> = {}): GatewayResponse {
  return { status, headers: { "content-type": "application/json", ...headers }, body };
}

function html(status: number, body: string): GatewayResponse {
  return { status, headers: { "content-type": "text/html; charset=utf-8" }, body };
}

function redirect(location: string): GatewayResponse {
  return { status: 302, headers: { location }, body: null };
}

function header(headers: Record<string, string>, name: string): string | undefined {
  const found = Object.entries(headers).find(([key]) => key.toLowerCase() === name.toLowerCase());
  return found?.[1];
}

function parseObjectBody(body: unknown, contentType: string | undefined): Record<string, unknown> {
  if (body && typeof body === "object" && !Array.isArray(body) && !(body instanceof URLSearchParams)) {
    return body as Record<string, unknown>;
  }
  if (body instanceof URLSearchParams) {
    return Object.fromEntries(body.entries());
  }
  if (typeof body !== "string") return {};
  const type = (contentType ?? "").toLowerCase();
  if (type.includes("application/json") || body.trim().startsWith("{")) {
    try {
      const parsed = JSON.parse(body) as unknown;
      return parsed && typeof parsed === "object" ? (parsed as Record<string, unknown>) : {};
    } catch {
      return {};
    }
  }
  return Object.fromEntries(new URLSearchParams(body).entries());
}

function asString(value: unknown): string | undefined {
  return typeof value === "string" && value.length > 0 ? value : undefined;
}

function hashesEqual(left: string, right: string): boolean {
  const a = Buffer.from(left, "utf8");
  const b = Buffer.from(right, "utf8");
  return a.length === b.length && timingSafeEqual(a, b);
}

function parseBasicAuth(headerValue: string | undefined): { clientId: string; secret: string } | null {
  if (!headerValue) return null;
  const match = /^Basic\s+(\S+)$/i.exec(headerValue.trim());
  if (!match) return null;
  let decoded: string;
  try {
    decoded = Buffer.from(match[1]!, "base64").toString("utf8");
  } catch {
    return null;
  }
  const split = decoded.indexOf(":");
  if (split < 0) return null;
  try {
    return {
      clientId: decodeURIComponent(decoded.slice(0, split)),
      secret: decodeURIComponent(decoded.slice(split + 1)),
    };
  } catch {
    return null;
  }
}

function loginPage(sessionId: string, error?: string): string {
  const message = error ? `<p>${error}</p>` : "";
  return `<!doctype html>
<html>
  <body>
    <h1>Sign in</h1>
    ${message}
    <form method="post" action="/approve">
      <input type="hidden" name="session_id" value="${sessionId}">
      <label>Email <input name="email" type="email"></label>
      <label>Password <input name="password" type="password"></label>
      <button name="action" value="approve" type="submit">Approve</button>
    </form>
  </body>
</html>`;
}

function authorizeRedirect(redirectUri: string, params: Record<string, string | undefined>): string {
  const url = new URL(redirectUri);
  for (const [key, value] of Object.entries(params)) {
    if (value !== undefined) url.searchParams.set(key, value);
  }
  return url.toString();
}

export function createOAuthApp(deps: { baseUrl: string; signIn: OAuthSignIn }): {
  handle: (req: OAuthRequest) => Promise<GatewayResponse>;
  stored: () => StoredOAuth;
} {
  const clients = new Map<string, ClientRecord>();
  const sessions = new Map<string, SessionRecord>();
  const codes: CodeRecord[] = [];
  const accessTokens: TokenRecord[] = [];
  const refreshTokens: TokenRecord[] = [];
  const rotatedRefreshTokens: RotatedRefresh[] = [];
  const clientSecretHashes: string[] = [];

  const stored = (): StoredOAuth => ({
    clientSecretHashes: [...clientSecretHashes],
    authCodeHashes: codes.map((code) => code.hash),
    accessTokenHashes: accessTokens.map((token) => token.hash),
    refreshTokenHashes: refreshTokens.map((token) => token.hash),
  });

  return {
    stored,
    async handle(req) {
      let url: URL;
      try {
        url = new URL(req.url);
      } catch {
        return json(400, { error: "invalid_request" });
      }
      const method = req.method.toUpperCase();
      const contentType = header(req.headers, "content-type");
      const body = parseObjectBody(req.body, contentType);

      if (method === "POST" && url.pathname === "/register") {
        const redirectUris = body.redirect_uris;
        if (!Array.isArray(redirectUris) || redirectUris.length === 0) {
          return json(400, { error: "invalid_client_metadata", error_description: "redirect_uris is required" });
        }
        for (const uri of redirectUris) {
          if (typeof uri !== "string" || !parseRedirectUri(uri).ok) {
            return json(400, { error: "invalid_redirect_uri" });
          }
        }
        const authMethod =
          typeof body.token_endpoint_auth_method === "string" ? body.token_endpoint_auth_method : "none";
        if (!["none", "client_secret_post", "client_secret_basic"].includes(authMethod)) {
          return json(400, { error: "invalid_client_metadata" });
        }
        const clientId = randomUUID();
        const clientSecret = authMethod === "none" ? null : newOpaqueToken();
        const secretHash = clientSecret ? hashSecret(clientSecret) : null;
        clients.set(clientId, {
          clientId,
          secretHash,
          authMethod,
          redirectUris: redirectUris as string[],
        });
        if (secretHash) clientSecretHashes.push(secretHash);
        return json(201, {
          client_id: clientId,
          ...(clientSecret ? { client_secret: clientSecret, client_secret_expires_at: 0 } : {}),
          redirect_uris: redirectUris,
          token_endpoint_auth_method: authMethod,
          grant_types: ["authorization_code", "refresh_token"],
          response_types: ["code"],
        });
      }

      if (method === "GET" && url.pathname === "/authorize") {
        const clientId = url.searchParams.get("client_id") ?? "";
        const redirectUri = url.searchParams.get("redirect_uri") ?? "";
        const state = url.searchParams.get("state") ?? undefined;
        const responseType = url.searchParams.get("response_type");
        const codeChallenge = url.searchParams.get("code_challenge") ?? undefined;
        const codeChallengeMethod = url.searchParams.get("code_challenge_method") ?? undefined;
        const resource = url.searchParams.get("resource") ?? undefined;

        const client = clients.get(clientId);
        if (!client) return json(400, { error: "invalid_client" });
        if (!redirectUri || !client.redirectUris.some((registered) => redirectMatches(registered, redirectUri))) {
          return json(400, { error: "invalid_request", error_description: "redirect_uri is not registered" });
        }
        const parsed = parseRedirectUri(redirectUri);
        if (!parsed.ok) return json(400, { error: "invalid_request" });

        const fail = (error: string, description: string) =>
          redirect(
            authorizeRedirect(redirectUri, {
              error,
              error_description: description,
              state,
              iss: issuerFor(deps.baseUrl),
            }),
          );

        if (responseType !== "code") return fail("unsupported_response_type", 'response_type must be "code"');
        if (!codeChallenge || !isValidCodeChallenge(codeChallenge)) {
          return fail("invalid_request", "code_challenge is required and must be an S256 challenge");
        }
        if (!pkceMethodAllowed(codeChallengeMethod)) {
          return fail("invalid_request", "code_challenge_method must be S256");
        }
        if (resource !== undefined && !resourceAllowed(resource, deps.baseUrl)) {
          return fail("invalid_target", "resource is not this server");
        }

        const sessionId = randomUUID();
        sessions.set(sessionId, {
          clientId,
          redirectUri,
          state: state ?? "",
          codeChallenge,
          resource,
          expiresAt: Date.now() + SESSION_TTL_MS,
        });
        return html(200, loginPage(sessionId));
      }

      if (method === "POST" && url.pathname === "/approve") {
        const sessionId = asString(body.session_id);
        const email = asString(body.email)?.trim().toLowerCase();
        const password = typeof body.password === "string" ? body.password : "";
        if (!sessionId || !email || !password) return json(400, { error: "invalid_request" });
        const session = sessions.get(sessionId);
        if (!session || session.expiresAt < Date.now()) {
          sessions.delete(sessionId);
          return json(400, { error: "session_expired" });
        }
        sessions.delete(sessionId);
        let userId: string | null;
        try {
          userId = await deps.signIn(email, password);
        } catch {
          if (!sessions.has(sessionId)) sessions.set(sessionId, session);
          return json(500, { error: "server_error" });
        }
        if (!userId) {
          if (!sessions.has(sessionId)) sessions.set(sessionId, session);
          return html(400, loginPage(sessionId, "Sign-in failed"));
        }

        const code = newOpaqueToken();
        codes.push({
          hash: hashSecret(code),
          clientId: session.clientId,
          userId,
          redirectUri: session.redirectUri,
          codeChallenge: session.codeChallenge,
          resource: session.resource,
          expiresAt: Date.now() + CODE_TTL_MS,
          consumed: false,
        });
        return redirect(
          authorizeRedirect(session.redirectUri, {
            code,
            state: session.state || undefined,
            iss: issuerFor(deps.baseUrl),
          }),
        );
      }

      if (method === "POST" && url.pathname === "/token") {
        const grantType = asString(body.grant_type);
        const basic = parseBasicAuth(header(req.headers, "authorization"));
        if (grantType === "refresh_token") {
          const refresh = asString(body.refresh_token);
          if (!refresh) return json(400, { error: "invalid_request" });
          const hash = hashSecret(refresh);
          const rotated = rotatedRefreshTokens.find((token) => token.hash === hash);
          if (rotated) {
            revokeFamily(rotated.familyId);
            return json(400, { error: "invalid_grant" });
          }
          const index = refreshTokens.findIndex((token) => token.hash === hash);
          if (index === -1) return json(400, { error: "invalid_grant" });
          const current = refreshTokens[index]!;
          if (current.expiresAt < Date.now()) {
            refreshTokens.splice(index, 1);
            return json(400, { error: "invalid_grant" });
          }
          const presentedClientId = asString(body.client_id) ?? basic?.clientId;
          if (current.clientId) {
            const client = clients.get(current.clientId);
            if (client?.secretHash) {
              const auth = authenticateClient(client, body, basic, presentedClientId);
              if (!auth.ok) return auth.response;
              if (!presentedClientId || presentedClientId !== current.clientId) {
                return json(400, { error: "invalid_grant" });
              }
            }
          }
          refreshTokens.splice(index, 1);
          rotatedRefreshTokens.push({ hash: current.hash, familyId: current.familyId });
          return issueTokens(current.userId, current.clientId, current.familyId);
        }
        if (grantType !== "authorization_code") {
          return json(400, { error: grantType ? "unsupported_grant_type" : "invalid_request" });
        }

        const code = asString(body.code);
        const clientId = asString(body.client_id) ?? basic?.clientId;
        const redirectUri = asString(body.redirect_uri);
        const verifier = asString(body.code_verifier);
        if (!code || !clientId) return json(400, { error: "invalid_request" });
        const client = clients.get(clientId);
        if (!client) return json(401, { error: "invalid_client" });
        const auth = authenticateClient(client, body, basic, clientId);
        if (!auth.ok) return auth.response;

        const hash = hashSecret(code);
        const record = codes.find((entry) => entry.hash === hash);
        if (!record) {
          return json(400, { error: "invalid_grant" });
        }
        if (record.consumed) {
          if (record.familyId) revokeFamily(record.familyId);
          return json(400, { error: "invalid_grant" });
        }
        if (record.expiresAt < Date.now()) {
          return json(400, { error: "invalid_grant" });
        }
        if (record.clientId !== clientId) return json(400, { error: "invalid_grant" });
        if (!redirectUri || redirectUri !== record.redirectUri) {
          return json(400, { error: "invalid_grant" });
        }
        if (!verifier || !verifierMatchesChallenge(verifier, record.codeChallenge)) {
          return json(400, { error: "invalid_grant" });
        }
        const resource = asString(body.resource);
        if (resource && !resourceAllowed(resource, deps.baseUrl)) {
          return json(400, { error: "invalid_target" });
        }
        const familyId = randomUUID();
        record.consumed = true;
        record.familyId = familyId;
        return issueTokens(record.userId, clientId, familyId);
      }

      return json(404, { error: "not_found" });
    },
  };

  function authenticateClient(
    client: ClientRecord,
    body: Record<string, unknown>,
    basic: { clientId: string; secret: string } | null,
    presentedClientId: string | undefined,
  ): { ok: true } | { ok: false; response: GatewayResponse } {
    if (!client.secretHash || client.authMethod === "none") return { ok: true };
    if (presentedClientId && presentedClientId !== client.clientId) {
      return { ok: false, response: json(401, { error: "invalid_client" }) };
    }
    let presented: string | undefined;
    if (client.authMethod === "client_secret_basic") {
      if (!basic || basic.clientId !== client.clientId) {
        return { ok: false, response: json(401, { error: "invalid_client" }) };
      }
      presented = basic.secret;
    } else {
      presented = asString(body.client_secret);
    }
    if (!presented || !hashesEqual(hashSecret(presented), client.secretHash)) {
      return { ok: false, response: json(401, { error: "invalid_client" }) };
    }
    return { ok: true };
  }

  function revokeFamily(familyId: string): void {
    for (let i = accessTokens.length - 1; i >= 0; i -= 1) {
      if (accessTokens[i]!.familyId === familyId) accessTokens.splice(i, 1);
    }
    for (let i = refreshTokens.length - 1; i >= 0; i -= 1) {
      if (refreshTokens[i]!.familyId === familyId) refreshTokens.splice(i, 1);
    }
    for (let i = rotatedRefreshTokens.length - 1; i >= 0; i -= 1) {
      if (rotatedRefreshTokens[i]!.familyId === familyId) rotatedRefreshTokens.splice(i, 1);
    }
  }

  function issueTokens(userId: string, clientId: string | null, familyId: string): GatewayResponse {
    const access = newOpaqueToken();
    const refresh = newOpaqueToken();
    accessTokens.push({
      hash: hashSecret(access),
      userId,
      clientId,
      expiresAt: Date.now() + ACCESS_TTL_MS,
      familyId,
    });
    refreshTokens.push({
      hash: hashSecret(refresh),
      userId,
      clientId,
      expiresAt: Date.now() + REFRESH_TTL_MS,
      familyId,
    });
    return json(200, {
      access_token: access,
      token_type: "Bearer",
      expires_in: ACCESS_TTL_MS / 1000,
      refresh_token: refresh,
    });
  }
}
