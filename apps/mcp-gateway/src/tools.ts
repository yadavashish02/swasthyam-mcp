import { notImplemented } from "./errors.js";
import type { NutritiondClient } from "./backend.js";

export type ToolContext = {
  userId: string;
  backend: NutritiondClient;
  alcoholTracking: boolean;
};

export type ToolResult = {
  text: string;
  structuredContent?: unknown;
  isError?: boolean;
};

export async function callTool(
  _name: string,
  _args: Record<string, unknown>,
  _ctx: ToolContext,
): Promise<ToolResult> {
  return notImplemented("callTool");
}
