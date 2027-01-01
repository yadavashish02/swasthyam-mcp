import assert from "node:assert/strict";
import { describe, test } from "node:test";
import {
  REDIRECT_URI_MAX_LENGTH,
  isValidCodeChallenge,
  isValidCodeVerifier,
  normalizeResource,
  parseRedirectUri,
  pkceMethodAllowed,
  pkceS256,
  redirectMatches,
  resourceAllowed,
  verifierMatchesChallenge,
} from "../src/oauth-validate.js";
import { hashSecret, newOpaqueToken } from "../src/token-hash.js";
import {
  authorizationServerMetadata,
  issuerFor,
  mcpResourceUrl,
  protectedResourceMetadata,
  resourceMetadataUrl,
} from "../src/discovery.js";

describe("redirect URIs", () => {
  test("https, loopback http, and private-use schemes are allowed", () => {
    assert.equal(parseRedirectUri("https://claude.ai/api/mcp/auth_callback").ok, true);
    assert.equal(parseRedirectUri("http://localhost:3118/callback").ok, true);
    assert.equal(parseRedirectUri("http://127.0.0.1/callback").ok, true);
    assert.equal(parseRedirectUri("cursor://anysphere.cursor-mcp/oauth/callback").ok, true);
    assert.equal(parseRedirectUri("http://[::1]:9/cb").ok, true);
  });

  test("dangerous or non-loopback http redirects are refused", () => {
    for (const uri of [
      "http://evil.example/callback",
      "javascript:alert(1)",
      "https://claude.ai/cb#frag",
      "https://user:pass@claude.ai/cb",
      "/relative",
      "http://127.1/cb",
      "http://2130706433/cb",
      "http://localhost.evil.example/cb",
    ]) {
      assert.equal(parseRedirectUri(uri).ok, false, uri);
    }
  });

  test("ms-msdt, search-ms, and ms-officecmd redirects are refused while cursor stays allowed", () => {
    assert.equal(parseRedirectUri("cursor://anysphere.cursor-mcp/oauth/callback").ok, true);
    assert.equal(parseRedirectUri("javascript:alert(1)").ok, false);
    assert.equal(parseRedirectUri("http://[::1]:9/cb").ok, true);
    for (const uri of ["ms-msdt:/callback", "search-ms:/callback", "ms-officecmd:/callback"]) {
      assert.equal(parseRedirectUri(uri).ok, false, uri);
    }
  });

  test("redirect URIs have a length cap", () => {
    const base = "https://claude.ai/";
    const atCap = base + "a".repeat(REDIRECT_URI_MAX_LENGTH - base.length);
    assert.equal(parseRedirectUri(atCap).ok, true);
    assert.equal(parseRedirectUri(atCap + "a").ok, false);
  });

  test("matching is exact, except loopback ignores the port", () => {
    assert.equal(
      redirectMatches("https://claude.ai/cb", "https://claude.ai/cb"),
      true,
    );
    assert.equal(
      redirectMatches("https://claude.ai/cb", "https://claude.ai/cb/"),
      false,
    );
    assert.equal(
      redirectMatches("http://localhost:3000/cb", "http://localhost:9999/cb"),
      true,
    );
    assert.equal(
      redirectMatches("http://localhost/cb", "http://127.0.0.1/cb"),
      false,
    );
  });
});

describe("PKCE", () => {
  test("only S256 is allowed", () => {
    assert.equal(pkceMethodAllowed("S256"), true);
    assert.equal(pkceMethodAllowed(undefined), false);
    assert.equal(pkceMethodAllowed("plain"), false);
  });

  test("challenge and verifier shapes", () => {
    const verifier = "a".repeat(43);
    const challenge = pkceS256(verifier);
    assert.equal(isValidCodeVerifier(verifier), true);
    assert.equal(isValidCodeChallenge(challenge), true);
    assert.equal(verifierMatchesChallenge(verifier, challenge), true);
    assert.equal(verifierMatchesChallenge(verifier, "b".repeat(43)), false);
    assert.equal(verifierMatchesChallenge(verifier, null), false);
  });

  test("pkceS256 matches the RFC 7636 Appendix B vector", () => {
    assert.equal(
      pkceS256("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
      "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM",
    );
  });

  test("verifier and challenge lengths follow RFC 7636", () => {
    assert.equal(isValidCodeVerifier("a".repeat(43)), true);
    assert.equal(isValidCodeVerifier("a".repeat(128)), true);
    assert.equal(isValidCodeVerifier("a".repeat(42)), false);
    assert.equal(isValidCodeVerifier("a".repeat(129)), false);
    assert.equal(isValidCodeChallenge("a".repeat(43)), true);
    assert.equal(isValidCodeChallenge("a".repeat(42)), false);
    assert.equal(isValidCodeChallenge("a".repeat(42) + "="), false);
  });
});

describe("resource indicators", () => {
  const base = "https://swasthyam.example";

  test("this server's /mcp resource is accepted, including a tools query", () => {
    assert.equal(resourceAllowed("https://swasthyam.example/mcp", base), true);
    assert.equal(resourceAllowed("https://swasthyam.example/mcp?tools=meals,water", base), true);
    assert.equal(
      normalizeResource("HTTPS://Swasthyam.Example/mcp/"),
      "https://swasthyam.example/mcp",
    );
  });

  test("a foreign or malformed resource is refused", () => {
    assert.equal(resourceAllowed("https://evil.example/mcp", base), false);
    assert.equal(resourceAllowed("https://swasthyam.example", base), false);
    assert.equal(resourceAllowed("https://swasthyam.example/other", base), false);
    assert.equal(resourceAllowed("https://swasthyam.example/mcp#x", base), false);
    assert.equal(normalizeResource("not a url"), null);
  });
});

describe("token hashing", () => {
  test("hashSecret matches the sha256 vector Postgres uses", () => {
    assert.equal(
      hashSecret("abc"),
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
    );
    assert.equal(
      hashSecret("é"),
      "4a99557e4033c3539de2eb65472017cad5f9557f7a0625a09f1c3f6e2ba69c4c",
    );
  });

  test("newOpaqueToken is 32 bytes of base64url", () => {
    const token = newOpaqueToken();
    assert.match(token, /^[A-Za-z0-9_-]{43}$/);
    assert.equal(Buffer.from(token, "base64url").length, 32);
    assert.notEqual(newOpaqueToken(), newOpaqueToken());
  });
});

describe("OAuth discovery", () => {
  const base = "https://swasthyam.example";

  test("resource identifier includes the /mcp path", () => {
    assert.equal(mcpResourceUrl(base), "https://swasthyam.example/mcp");
    assert.equal(
      resourceMetadataUrl(base),
      "https://swasthyam.example/.well-known/oauth-protected-resource/mcp",
    );
  });

  test("issuer is the bare origin and PKCE advertises S256 only", () => {
    assert.equal(issuerFor(base), base);
    const as = authorizationServerMetadata(base);
    assert.equal(as.issuer, base);
    assert.deepEqual(as.code_challenge_methods_supported, ["S256"]);
    const pr = protectedResourceMetadata(base, mcpResourceUrl(base));
    assert.equal(pr.resource, "https://swasthyam.example/mcp");
    assert.deepEqual(pr.authorization_servers, [base]);
    assert.equal(as.token_endpoint, "https://swasthyam.example/token");
    assert.equal(as.authorization_endpoint, "https://swasthyam.example/authorize");
    assert.equal(as.registration_endpoint, "https://swasthyam.example/register");
  });
});
