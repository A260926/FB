import type { InternalNamePath, StoreValue } from '../interface';

/**
 * Business identity of a row inside a keyed `Form.List`.
 * Only `string` and finite `number` are accepted.
 */
export type RowKey = string | number;

export interface RowIdentity {
  /**
   * Type-discriminated token used inside internal maps.
   * `'1'` (string) and `1` (number) never share a token.
   */
  token: string;
  /** The original value returned by `getRowKey`. */
  raw: RowKey;
}

function formatKey(key: unknown): string {
  if (key === undefined) {
    return 'undefined';
  }
  if (key === null) {
    return 'null';
  }
  if (typeof key === 'number') {
    // Covers `NaN` and `Infinity` which are not finite identities.
    return `number ${String(key)}`;
  }
  if (typeof key === 'string') {
    return `string ${JSON.stringify(key)}`;
  }
  return `${typeof key} ${JSON.stringify(key)}`;
}

function listLocation(listPath: InternalNamePath): string {
  return listPath.length ? `'${listPath.join('.')}'` : 'Form.List';
}

/**
 * Convert a raw `getRowKey` return value into a type-discriminated identity.
 * Throws an explicit error when the key is missing or invalid.
 */
export function createRowIdentity(
  key: unknown,
  listPath: InternalNamePath,
  index?: number,
): RowIdentity {
  if (typeof key === 'string') {
    return { token: `string:${key}`, raw: key };
  }

  if (typeof key === 'number' && Number.isFinite(key)) {
    return { token: `number:${key}`, raw: key };
  }

  const position = index === undefined ? '' : ` at index ${index}`;
  throw new Error(
    `[Form.List] \`getRowKey\` of ${listLocation(listPath)}${position} must return ` +
      `a string or a finite number as the row identity, but received ${formatKey(key)}.`,
  );
}

/**
 * Resolve and validate the identities of every row in the current list value.
 * Throws an explicit error on missing / invalid / duplicated keys.
 * String and number keys are compared by type, so `'1'` and `1` are allowed
 * to coexist as two different rows.
 */
export function resolveRowIdentities(
  values: StoreValue[],
  getRowKey: (value: StoreValue) => RowKey,
  listPath: InternalNamePath,
): RowIdentity[] {
  const identities: RowIdentity[] = [];
  const tokenToIndex = new Map<string, number>();

  values.forEach((value, index) => {
    const rawKey = getRowKey(value);
    const identity = createRowIdentity(rawKey, listPath, index);

    const duplicatedIndex = tokenToIndex.get(identity.token);
    if (duplicatedIndex !== undefined) {
      throw new Error(
        `[Form.List] Duplicate row key ${JSON.stringify(identity.raw)} in ${listLocation(
          listPath,
        )} at index ${duplicatedIndex} and ${index}. ` +
          '`getRowKey` must return a unique identity for every row within the same list. ' +
          "String and number keys are distinguished by type (e.g. '1' and 1 are different).",
      );
    }

    tokenToIndex.set(identity.token, index);
    identities.push(identity);
  });

  return identities;
}
