import { notImplemented } from "./errors.js";

export type AuthInfo = {
  userId: string;
};

// user_id comes from the verified MCP token, never from tool arguments.
export function userIdFromAuth(_auth: AuthInfo | null | undefined): string {
  return notImplemented("userIdFromAuth");
}

export function rejectCallerUserId(_args: Record<string, unknown>): void {
  return notImplemented("rejectCallerUserId");
}
