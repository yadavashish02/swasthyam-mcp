import { createHash, randomBytes } from "node:crypto";

// Lowercase sha256 hex of the UTF-8 bytes. Must match Postgres
// encode(sha256(convert_to(x, 'UTF8')), 'hex').
export function hashSecret(raw: string): string {
  return createHash("sha256").update(raw, "utf8").digest("hex");
}

// 32 random bytes, base64url: 43 characters, no padding.
export function newOpaqueToken(): string {
  return randomBytes(32).toString("base64url");
}
