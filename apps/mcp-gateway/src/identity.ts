import { ToolError } from "./errors.js";

export type AuthInfo = {
  userId: string;
};

// user_id comes from the verified MCP token, never from tool arguments.
export function userIdFromAuth(auth: AuthInfo | null | undefined): string {
  if (!auth || typeof auth.userId !== "string" || auth.userId.length === 0) {
    throw new ToolError("authenticated user_id is required");
  }
  return auth.userId;
}

export function rejectCallerUserId(args: Record<string, unknown>): void {
  if (
    Object.prototype.hasOwnProperty.call(args, "user_id") ||
    Object.prototype.hasOwnProperty.call(args, "userId")
  ) {
    throw new ToolError("user_id comes from the verified token, not from tool arguments");
  }
}
