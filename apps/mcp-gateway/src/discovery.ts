export const MCP_PATH = "/mcp";

function originOf(baseUrl: string): string {
  return baseUrl.endsWith("/") ? baseUrl.slice(0, -1) : baseUrl;
}

export function mcpResourceUrl(baseUrl: string): string {
  return `${originOf(baseUrl)}${MCP_PATH}`;
}

export function resourceMetadataUrl(baseUrl: string): string {
  return `${originOf(baseUrl)}/.well-known/oauth-protected-resource${MCP_PATH}`;
}

export function issuerFor(baseUrl: string): string {
  return originOf(baseUrl);
}

export function protectedResourceMetadata(
  baseUrl: string,
  resource: string,
): Record<string, unknown> {
  return {
    resource,
    authorization_servers: [issuerFor(baseUrl)],
    bearer_methods_supported: ["header"],
  };
}

export function authorizationServerMetadata(baseUrl: string): Record<string, unknown> {
  const origin = originOf(baseUrl);
  return {
    issuer: issuerFor(origin),
    authorization_endpoint: `${origin}/authorize`,
    token_endpoint: `${origin}/token`,
    registration_endpoint: `${origin}/register`,
    grant_types_supported: ["authorization_code", "refresh_token"],
    response_types_supported: ["code"],
    code_challenge_methods_supported: ["S256"],
    token_endpoint_auth_methods_supported: ["none", "client_secret_post", "client_secret_basic"],
    authorization_response_iss_parameter_supported: true,
  };
}
