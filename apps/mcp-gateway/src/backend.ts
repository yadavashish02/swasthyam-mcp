export function backendHeaders(userId: string, secret: string): Record<string, string> {
  return {
    "X-User-Id": userId,
    "X-Internal-Secret": secret,
  };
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

  async call(userId: string, method: string, path: string, body?: unknown): Promise<unknown> {
    const base = this._baseUrl.endsWith("/") ? this._baseUrl : `${this._baseUrl}/`;
    const url = new URL(path, base);
    const headers: Record<string, string> = {
      ...backendHeaders(userId, this._secret),
      Accept: "application/json",
    };
    const init: RequestInit = { method, headers };
    if (body !== undefined) {
      headers["Content-Type"] = "application/json";
      init.body = JSON.stringify(body);
    }
    const response = await this._fetch(url.toString(), init);
    const text = await response.text();
    let parsed: unknown = null;
    if (text.length > 0) {
      try {
        parsed = JSON.parse(text) as unknown;
      } catch {
        parsed = text;
      }
    }
    if (!response.ok) {
      const message =
        parsed && typeof parsed === "object" && parsed !== null && "error" in parsed
          ? String((parsed as { error: unknown }).error)
          : `nutritiond ${method} ${path} failed with ${response.status}`;
      throw new Error(message);
    }
    return parsed;
  }
}
