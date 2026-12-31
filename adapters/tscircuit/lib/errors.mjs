// Exit status values follow docs/architecture.md.
export const exitStatus = Object.freeze({
  internal_error: 1, invalid_input: 2, builder_failed: 5, timeout: 6,
  environment: 7, interrupted: 128, // Plus the signal number.
});

export class AdapterError extends Error {
  constructor(category, reason, message, recovery) {
    super(message);
    this.category = category;
    this.reason = reason;
    this.recovery = recovery ??
      'Correct the design. See docs/tscircuit-adapter.md for the subset.';
  }
}

export function refuse(reason, message, recovery) {
  throw new AdapterError('invalid_input', reason, message, recovery);
}
