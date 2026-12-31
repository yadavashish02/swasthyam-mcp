import assert from "node:assert/strict";
import { NotImplementedError } from "../src/errors.js";

// A stub throwing not-implemented is not a validation refusal.
export function assertRefused(fn: () => unknown, message?: string): void {
  try {
    fn();
  } catch (err) {
    if (err instanceof NotImplementedError) throw err;
    return;
  }
  assert.fail(message ?? "expected refusal");
}
