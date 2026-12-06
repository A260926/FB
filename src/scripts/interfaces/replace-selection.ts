/**
 * Validation failure codes for {@link Choices.replaceSelection}.
 *
 * Every failure is raised *before* any state is committed, so the Choices
 * instance (search input, filtered results, highlight position, backing
 * `<select>` and rendered items) is left exactly as it was before the call.
 */
export type ReplaceSelectionErrorCode =
  | 'invalid-values'
  | 'choice-not-found'
  | 'choice-disabled'
  | 'duplicate-value'
  | 'max-item-count';

/**
 * Thrown by {@link Choices.replaceSelection} when the requested replacement
 * cannot be validated or committed atomically.
 *
 * It extends `TypeError` (the error type Choices uses for invalid API usage)
 * and carries a {@link code} discriminator plus the offending {@link value}
 * when one is available.
 */
export class ReplaceSelectionError extends TypeError {
  code: ReplaceSelectionErrorCode;

  value?: string;

  constructor(code: ReplaceSelectionErrorCode, message: string, value?: string) {
    super(message);
    this.name = 'ReplaceSelectionError';
    this.code = code;
    this.value = value;

    // Ensure `instanceof ReplaceSelectionError` works when the bundle is
    // transpiled to ES5 (the built bundles target older browsers).
    Object.setPrototypeOf(this, ReplaceSelectionError.prototype);
  }
}

/**
 * The ordered set of existing choice values accepted by
 * {@link Choices.replaceSelection}.
 *
 * Rules:
 *
 * - Each entry is matched against an existing choice's `value` with the
 *   configured `valueComparer` (the same comparison used by
 *   `setChoiceByValue`), including choices hidden by the current search
 *   filter and choices inside groups.
 * - Entries must not reference a disabled choice (a disabled group disables
 *   every choice it contains).
 * - Entries must be unique under `valueComparer`; duplicate entries are
 *   rejected even when `duplicateItemsAllowed` is enabled.
 * - The number of entries must not exceed `maxItemCount` (and is capped at
 *   one for select-one / `singleModeForMultiSelect`).
 * - An empty array clears the current selection.
 *
 * The array order only controls where *newly added* items are placed: items
 * already selected keep their stable identity and their current order; new
 * items are appended at the end in input order.
 */
export type ReplaceSelectionValues = readonly string[];
