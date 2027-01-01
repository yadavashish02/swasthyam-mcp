import type { NutritiondClient } from "./backend.js";
import {
  authorizationServerMetadata,
  issuerFor,
  mcpResourceUrl,
  protectedResourceMetadata,
  resourceMetadataUrl,
} from "./discovery.js";
import { userIdFromAuth } from "./identity.js";
import { parseToolGroups, toolsForSelection } from "./tool-groups.js";
import { inputSchemaFor } from "./tool-schemas.js";
import { callTool } from "./tools.js";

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

type GatewayRequest = {
  method: string;
  url: string;
  headers: Record<string, string>;
  body?: unknown;
};

function header(headers: Record<string, string>, name: string): string | undefined {
  const found = Object.entries(headers).find(([key]) => key.toLowerCase() === name.toLowerCase());
  return found?.[1];
}

function json(status: number, body: unknown, headers: Record<string, string> = {}): GatewayResponse {
  return {
    status,
    headers: { "content-type": "application/json", ...headers },
    body,
  };
}

function parseBody(body: unknown): unknown {
  if (typeof body === "string") {
    if (body.trim() === "") return null;
    try {
      return JSON.parse(body) as unknown;
    } catch {
      return body;
    }
  }
  return body;
}

function unauthorized(baseUrl: string): GatewayResponse {
  return json(
    401,
    { error: "unauthorized", error_description: "Bearer token required" },
    { "www-authenticate": `Bearer resource_metadata="${resourceMetadataUrl(baseUrl)}"` },
  );
}

function discoveryResponse(pathname: string, baseUrl: string): GatewayResponse | null {
  const origin = issuerFor(baseUrl);
  if (
    pathname === "/.well-known/oauth-protected-resource" ||
    pathname === "/.well-known/oauth-protected-resource/"
  ) {
    return json(200, protectedResourceMetadata(origin, mcpResourceUrl(origin)));
  }
  if (
    pathname === "/.well-known/oauth-protected-resource/mcp" ||
    pathname === "/mcp/.well-known/oauth-protected-resource"
  ) {
    return json(200, protectedResourceMetadata(origin, mcpResourceUrl(origin)));
  }
  if (
    pathname === "/.well-known/oauth-authorization-server" ||
    pathname === "/.well-known/oauth-authorization-server/mcp" ||
    pathname === "/mcp/.well-known/oauth-authorization-server"
  ) {
    return json(200, authorizationServerMetadata(origin));
  }
  return null;
}

function rpcError(id: unknown, code: number, message: string, status = 200): GatewayResponse {
  return json(status, { jsonrpc: "2.0", id: id ?? null, error: { code, message } });
}

function rpcResult(id: unknown, result: unknown): GatewayResponse {
  return json(200, { jsonrpc: "2.0", id: id ?? null, result });
}

export function createGateway(deps: GatewayDeps): {
  handle: (req: GatewayRequest) => Promise<GatewayResponse>;
} {
  return {
    async handle(req) {
      let url: URL;
      try {
        url = new URL(req.url);
      } catch {
        return json(400, { error: "invalid_request" });
      }

      const discovery = discoveryResponse(url.pathname, deps.baseUrl);
      if (discovery) return discovery;

      if (url.pathname !== "/mcp") {
        return json(404, { error: "not_found" });
      }

      const authHeader = header(req.headers, "authorization");
      if (!authHeader || !authHeader.toLowerCase().startsWith("bearer ")) {
        return unauthorized(deps.baseUrl);
      }
      const token = authHeader.slice(7).trim();
      if (!token) return unauthorized(deps.baseUrl);

      const payload = parseBody(req.body);
      const rpc = payload && typeof payload === "object" ? (payload as Record<string, unknown>) : {};
      const id = rpc.id ?? null;

      let lookup: TokenLookup;
      try {
        lookup = await deps.lookupToken(token);
      } catch {
        lookup = { status: "unavailable" };
      }

      if (lookup.status === "unavailable") {
        return json(
          503,
          {
            jsonrpc: "2.0",
            id,
            error: { code: -32000, message: "Unable to verify token right now, retry shortly" },
          },
          { "retry-after": "5" },
        );
      }
      if (lookup.status !== "valid") {
        return unauthorized(deps.baseUrl);
      }

      const userId = userIdFromAuth({ userId: lookup.userId });
      const toolsValues = url.searchParams.getAll("tools");
      const toolsParam = toolsValues.length === 0 ? null : toolsValues.join(",");
      const selection = parseToolGroups(toolsParam);
      if (!selection.ok) {
        return json(400, {
          jsonrpc: "2.0",
          id,
          error: { code: -32602, message: selection.error },
        });
      }

      const allowed = new Set(toolsForSelection(selection.groups));
      const method = typeof rpc.method === "string" ? rpc.method : "";

      if (method === "initialize") {
        return rpcResult(id, {
          protocolVersion: "2025-11-25",
          capabilities: { tools: { listChanged: false } },
          serverInfo: { name: "swasthyam-mcp", version: "0.1.0" },
        });
      }
      if (method === "ping") {
        return rpcResult(id, {});
      }
      if (method.startsWith("notifications/")) {
        return { status: 202, headers: {}, body: null };
      }
      if (method === "tools/list") {
        return rpcResult(id, {
          tools: toolsForSelection(selection.groups).map((name) => ({
            name,
            description: name,
            inputSchema: inputSchemaFor(name),
          })),
        });
      }
      if (method === "tools/call") {
        const params = rpc.params && typeof rpc.params === "object" ? (rpc.params as Record<string, unknown>) : {};
        const name = typeof params.name === "string" ? params.name : "";
        const args =
          params.arguments && typeof params.arguments === "object" && !Array.isArray(params.arguments)
            ? (params.arguments as Record<string, unknown>)
            : {};
        if (!allowed.has(name)) {
          return rpcResult(id, {
            content: [{ type: "text", text: `tool ${name} is not available for this connection` }],
            isError: true,
          });
        }
        let alcoholTracking = false;
        try {
          const profile = await deps.backend.call(userId, "GET", "/v1/profile");
          alcoholTracking =
            !!profile &&
            typeof profile === "object" &&
            (profile as { alcohol_tracking?: unknown }).alcohol_tracking === true;
        } catch (err) {
          const text = err instanceof Error ? err.message : "Unable to load profile";
          return rpcResult(id, {
            content: [{ type: "text", text }],
            isError: true,
          });
        }
        const result = await callTool(name, args, {
          userId,
          backend: deps.backend,
          alcoholTracking,
        });
        return rpcResult(id, {
          content: [{ type: "text", text: result.text }],
          structuredContent: result.structuredContent,
          isError: result.isError ?? false,
        });
      }
      return rpcError(id, -32601, `method not found: ${method}`);
    },
  };
}
