import { notImplemented } from "./errors.js";

export function backendHeaders(_userId: string, _secret: string): Record<string, string> {
  return notImplemented("backendHeaders");
}

export type BackendCall = {
  method: string;
  path: string;
  userId: string;
  headers: Record<string, string>;
  body?: unknown;
};

export class NutritiondClient {
  constructor(
    readonly _baseUrl: string,
    readonly _secret: string,
    readonly _fetch: typeof fetch = fetch,
  ) {}

  call(_userId: string, _method: string, _path: string, _body?: unknown): Promise<unknown> {
    return notImplemented("NutritiondClient.call");
  }
}
