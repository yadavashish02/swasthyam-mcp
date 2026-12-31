export class NotImplementedError extends Error {
  constructor(name: string) {
    super(`not implemented: ${name}`);
    this.name = "NotImplementedError";
  }
}

export class ToolError extends Error {
  constructor(message: string) {
    super(message);
    this.name = "ToolError";
  }
}

export function notImplemented(name: string): never {
  throw new NotImplementedError(name);
}
