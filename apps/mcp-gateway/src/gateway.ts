import { notImplemented } from "./errors.js";
import type { NutritiondClient } from "./backend.js";

export type TokenLookup =
  | { status: "valid"; userId: string }
  | { status: "invalid" }
  | { status: "unavailable" };

export type GatewayDeps = {
  baseUrl: string;
  backend: NutritiondClient;
  lookupToken: (token: string) => Promise<TokenLookup>;
};

export type GatewayResponse = {
  status: number;
  headers: Record<string, string>;
  body: unknown;
};

export function createGateway(_deps: GatewayDeps): {
  handle: (req: {
    method: string;
    url: string;
    headers: Record<string, string>;
    body?: unknown;
  }) => Promise<GatewayResponse>;
} {
  return notImplemented("createGateway");
}
