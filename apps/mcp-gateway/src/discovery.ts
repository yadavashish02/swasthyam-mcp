import { notImplemented } from "./errors.js";

export const MCP_PATH = "/mcp";

export function mcpResourceUrl(_baseUrl: string): string {
  return notImplemented("mcpResourceUrl");
}

export function resourceMetadataUrl(_baseUrl: string): string {
  return notImplemented("resourceMetadataUrl");
}

export function issuerFor(_baseUrl: string): string {
  return notImplemented("issuerFor");
}

export function protectedResourceMetadata(
  _baseUrl: string,
  _resource: string,
): Record<string, unknown> {
  return notImplemented("protectedResourceMetadata");
}

export function authorizationServerMetadata(_baseUrl: string): Record<string, unknown> {
  return notImplemented("authorizationServerMetadata");
}
