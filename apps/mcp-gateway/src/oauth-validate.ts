import { createHash, timingSafeEqual } from "node:crypto";
import { MCP_PATH, mcpResourceUrl } from "./discovery.js";

export type RedirectKind = "https" | "loopback" | "custom";
export type ParsedRedirect =
  | { ok: true; kind: RedirectKind; url: URL }
  | { ok: false; reason: string };

export const REDIRECT_URI_MAX_LENGTH = 2000;

const DENIED_SCHEMES: ReadonlySet<string> = new Set([
  "javascript",
  "data",
  "file",
  "vbscript",
  "blob",
  "about",
  "ftp",
  "ws",
  "wss",
  "http",
  "https",
  "x-safari-http",
  "x-safari-https",
  "googlechrome",
  "googlechromes",
  "microsoft-edge",
  "microsoft-edge-http",
  "microsoft-edge-https",
  "firefox",
  "opera-http",
  "opera-https",
  "brave",
  "intent",
  "view-source",
  "jar",
  "filesystem",
  "feed",
  "chrome",
  "chrome-extension",
  "moz-extension",
  "resource",
  "ms-msdt",
  "search-ms",
  "ms-officecmd",
]);

const LOOPBACK_HOSTS: ReadonlySet<string> = new Set(["localhost", "127.0.0.1", "[::1]"]);

const URI_CHARS = /^[A-Za-z0-9\-._~:/?#[\]@!$&'()*+,;=%]+$/;
const BAD_PERCENT = /%(?![0-9A-Fa-f]{2})/;
const SCHEME = /^([A-Za-z][A-Za-z0-9+.-]*):/;
const HTTPS_HOST =
  /^(?:[a-z0-9](?:[a-z0-9-]*[a-z0-9])?(?:\.[a-z0-9](?:[a-z0-9-]*[a-z0-9])?)*|\[[0-9a-f:.]+\])$/;

// Match the authority as written so numeric IPv4 tricks cannot become loopback
// after WHATWG normalization.
const LOOPBACK_RAW =
  /^(http):\/\/(localhost|127\.0\.0\.1|\[::1\])(?::(\d{1,5}))?([/?].*)?$/i;

function rawHost(uri: string, scheme: string): string | null {
  const rest = uri.slice(scheme.length + 3);
  const end = rest.search(/[/?#]/);
  const authority = end === -1 ? rest : rest.slice(0, end);
  if (authority.includes("@")) return null;
  if (authority.startsWith("[")) {
    const close = authority.indexOf("]");
    return close === -1 ? authority : authority.slice(0, close + 1);
  }
  const colon = authority.indexOf(":");
  return colon === -1 ? authority : authority.slice(0, colon);
}

function parseWebRedirect(uri: string, scheme: "https" | "http", url: URL): ParsedRedirect {
  if (uri.slice(scheme.length + 1, scheme.length + 3) !== "//") {
    return { ok: false, reason: "redirect_uri must be an absolute URI" };
  }
  const host = rawHost(uri, scheme);
  if (host === null) {
    return { ok: false, reason: "redirect_uri must not contain userinfo" };
  }
  if (scheme === "http") {
    if (!LOOPBACK_RAW.test(uri) || !LOOPBACK_HOSTS.has(url.hostname)) {
      return {
        ok: false,
        reason: "http redirect_uri is only allowed for localhost, 127.0.0.1 or [::1]",
      };
    }
    return { ok: true, kind: "loopback", url };
  }
  if (host === "" || host.toLowerCase() !== url.hostname) {
    return { ok: false, reason: "redirect_uri host is not in canonical form" };
  }
  if (!HTTPS_HOST.test(url.hostname)) {
    return { ok: false, reason: "redirect_uri host is not a valid hostname" };
  }
  return { ok: true, kind: "https", url };
}

export function parseRedirectUri(uri: string): ParsedRedirect {
  if (typeof uri !== "string" || uri.length === 0) {
    return { ok: false, reason: "redirect_uri is empty" };
  }
  if (uri.length > REDIRECT_URI_MAX_LENGTH) {
    return {
      ok: false,
      reason: `redirect_uri exceeds ${REDIRECT_URI_MAX_LENGTH} characters`,
    };
  }
  if (!URI_CHARS.test(uri)) {
    return { ok: false, reason: "redirect_uri contains characters not allowed in a URI" };
  }
  if (BAD_PERCENT.test(uri)) {
    return { ok: false, reason: "redirect_uri contains a malformed percent-encoding" };
  }
  if (uri.includes("#")) {
    return { ok: false, reason: "redirect_uri must not contain a fragment" };
  }
  const schemeMatch = SCHEME.exec(uri);
  if (!schemeMatch) {
    return { ok: false, reason: "redirect_uri must be an absolute URI" };
  }
  let url: URL;
  try {
    url = new URL(uri);
  } catch {
    return { ok: false, reason: "redirect_uri must be an absolute URI" };
  }
  const scheme = schemeMatch[1]!.toLowerCase();
  if (url.protocol !== `${scheme}:`) {
    return { ok: false, reason: "redirect_uri scheme is ambiguous" };
  }
  if (url.username !== "" || url.password !== "") {
    return { ok: false, reason: "redirect_uri must not contain userinfo" };
  }

  if (scheme === "https" || scheme === "http") {
    return parseWebRedirect(uri, scheme, url);
  }

  if (DENIED_SCHEMES.has(scheme)) {
    return { ok: false, reason: `redirect_uri scheme "${scheme}" is not allowed` };
  }
  return { ok: true, kind: "custom", url };
}

export function isLoopbackRedirect(uri: string): boolean {
  const parsed = parseRedirectUri(uri);
  return parsed.ok && parsed.kind === "loopback";
}

export function redirectMatches(registered: string, presented: string): boolean {
  const p = parseRedirectUri(presented);
  if (!p.ok) return false;
  if (registered === presented) return true;
  if (p.kind !== "loopback") return false;
  if (!isLoopbackRedirect(registered)) return false;
  const r = LOOPBACK_RAW.exec(registered);
  const q = LOOPBACK_RAW.exec(presented);
  if (!r || !q) return false;
  return (
    r[1]!.toLowerCase() === q[1]!.toLowerCase() &&
    r[2]!.toLowerCase() === q[2]!.toLowerCase() &&
    (r[4] ?? "") === (q[4] ?? "")
  );
}

export function isValidCodeChallenge(challenge: string): boolean {
  return typeof challenge === "string" && /^[A-Za-z0-9_-]{43}$/.test(challenge);
}

export function isValidCodeVerifier(verifier: string): boolean {
  return typeof verifier === "string" && /^[A-Za-z0-9._~-]{43,128}$/.test(verifier);
}

function base64URLEncode(buffer: Buffer): string {
  return buffer.toString("base64").replace(/\+/g, "-").replace(/\//g, "_").replace(/=/g, "");
}

export function pkceS256(verifier: string): string {
  return base64URLEncode(createHash("sha256").update(verifier).digest());
}

function challengeMatches(computed: string, stored: string): boolean {
  const a = Buffer.from(computed, "utf8");
  const b = Buffer.from(stored, "utf8");
  return a.length === b.length && timingSafeEqual(a, b);
}

export function verifierMatchesChallenge(
  verifier: string,
  challenge: string | null | undefined,
): boolean {
  if (!challenge || !isValidCodeVerifier(verifier)) return false;
  return challengeMatches(pkceS256(verifier), challenge);
}

export function pkceMethodAllowed(method: string | undefined): boolean {
  return method === "S256";
}

export function normalizeResource(resource: string): string | null {
  if (typeof resource !== "string" || resource.length === 0) return null;
  if (!SCHEME.test(resource) || resource.includes("#")) return null;
  let url: URL;
  try {
    url = new URL(resource);
  } catch {
    return null;
  }
  if (url.protocol !== "https:" && url.protocol !== "http:") return null;
  if (url.username !== "" || url.password !== "") return null;
  const path = url.pathname.endsWith("/") ? url.pathname.slice(0, -1) : url.pathname;
  const onlyPicksTools =
    path === MCP_PATH && [...url.searchParams.keys()].every((k) => k === "tools");
  const search = onlyPicksTools ? "" : url.search;
  return `${url.protocol}//${url.host}${path}${search}`;
}

export function resourceAllowed(resource: string, baseUrl: string): boolean {
  const n = normalizeResource(resource);
  if (n === null) return false;
  return n === normalizeResource(mcpResourceUrl(baseUrl));
}
