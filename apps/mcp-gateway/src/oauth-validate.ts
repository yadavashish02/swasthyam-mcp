import { notImplemented } from "./errors.js";

export type RedirectKind = "https" | "loopback" | "custom";
export type ParsedRedirect =
  | { ok: true; kind: RedirectKind; url: URL }
  | { ok: false; reason: string };

export function parseRedirectUri(_uri: string): ParsedRedirect {
  return notImplemented("parseRedirectUri");
}

export function redirectMatches(_registered: string, _presented: string): boolean {
  return notImplemented("redirectMatches");
}

export function isValidCodeChallenge(_challenge: string): boolean {
  return notImplemented("isValidCodeChallenge");
}

export function isValidCodeVerifier(_verifier: string): boolean {
  return notImplemented("isValidCodeVerifier");
}

export function pkceS256(_verifier: string): string {
  return notImplemented("pkceS256");
}

export function verifierMatchesChallenge(
  _verifier: string,
  _challenge: string | null | undefined,
): boolean {
  return notImplemented("verifierMatchesChallenge");
}

export function pkceMethodAllowed(_method: string | undefined): boolean {
  return notImplemented("pkceMethodAllowed");
}

export const REDIRECT_URI_MAX_LENGTH = 2000;

export function normalizeResource(_resource: string): string | null {
  return notImplemented("normalizeResource");
}

export function resourceAllowed(_resource: string, _baseUrl: string): boolean {
  return notImplemented("resourceAllowed");
}
