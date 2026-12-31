import { notImplemented } from "./errors.js";
import type { GatewayResponse } from "./gateway.js";

export type OAuthSignIn = (
  email: string,
  password: string,
) => Promise<string | null>;

export type StoredOAuth = {
  clientSecretHashes: string[];
  authCodeHashes: string[];
  accessTokenHashes: string[];
  refreshTokenHashes: string[];
};

export function createOAuthApp(_deps: {
  baseUrl: string;
  signIn: OAuthSignIn;
}): {
  handle: (req: {
    method: string;
    url: string;
    headers: Record<string, string>;
    body?: unknown;
  }) => Promise<GatewayResponse>;
  stored: () => StoredOAuth;
} {
  return notImplemented("createOAuthApp");
}
