import type {
  CompositeDecodeErrors,
  CompositeDraftRecord,
  CompositeEncodedParts,
  CompositePartError,
  Ref,
} from '../types';
import cloneObject from '../utils/cloneObject';
import isObject from '../utils/isObject';

const isNil = (value: unknown) => value === undefined || value === null;

/**
 * Map either an array or a name-keyed object of fragments onto the declared
 * `parts` order, coercing each fragment to its input string.
 */
export const normalizeEncodedParts = (
  encoded: CompositeEncodedParts | undefined,
  order: readonly string[],
): Record<string, string> => {
  const result: Record<string, string> = {};

  if (Array.isArray(encoded)) {
    for (let index = 0; index < order.length; index++) {
      result[order[index]] = isNil(encoded[index])
        ? ''
        : String(encoded[index]);
    }
    return result;
  }

  for (const part of order) {
    const raw = encoded && (encoded as Record<string, unknown>)[part];
    result[part] = isNil(raw) ? '' : String(raw);
  }

  return result;
};

export const encodeRecord = (
  record: CompositeDraftRecord,
  value: unknown,
): Record<string, string> =>
  normalizeEncodedParts(record.encode(value), record.order);

const normalizeError = (error: CompositePartError): CompositePartError =>
  typeof error === 'string'
    ? error
    : isObject(error)
      ? cloneObject(error)
      : String(error);

export const normalizeDecodeErrors = (
  errors: CompositeDecodeErrors | undefined,
): CompositeDecodeErrors | undefined => {
  if (!errors) {
    return undefined;
  }

  const normalized: CompositeDecodeErrors = {};

  for (const key of Object.keys(errors)) {
    const error = (errors as Record<string, CompositePartError>)[key];
    if (error !== undefined) {
      normalized[key] = normalizeError(error);
    }
  }

  return Object.keys(normalized).length ? normalized : undefined;
};

const areDraftsEqual = (
  left: Record<string, string>,
  right: Record<string, string>,
  order: readonly string[],
): boolean => {
  for (const part of order) {
    if (left[part] !== right[part]) {
      return false;
    }
  }

  return true;
};

/**
 * A composite draft is dirty when its fragments differ from the fragments
 * produced by encoding the field's current default canonical value. This is
 * deliberately separate from canonical-value dirtiness so a half-typed
 * fragment that happens to decode to the default value still counts as an
 * edit.
 */
export const computeCompositeDirty = (
  record: CompositeDraftRecord,
): boolean => {
  if (!record.encodedDefault) {
    return Object.keys(record.draft).some((part) => record.draft[part] !== '');
  }

  return !areDraftsEqual(record.draft, record.encodedDefault, record.order);
};

export const firstInvalidPart = (
  record: CompositeDraftRecord,
): string | undefined => {
  if (!record.errors) {
    return undefined;
  }

  for (const part of record.order) {
    if (record.errors[part] !== undefined) {
      return part;
    }
  }

  return undefined;
};

export const compositePartErrorToFieldError = (
  record: CompositeDraftRecord,
):
  | { type: string; message?: string; types?: CompositeDecodeErrors }
  | undefined => {
  if (record.status !== 'invalid') {
    return undefined;
  }

  const part = firstInvalidPart(record);
  const error = part ? record.errors?.[part] : undefined;
  const message =
    typeof error === 'string'
      ? error
      : isObject(error) && typeof error.message === 'string'
        ? error.message
        : undefined;

  return {
    type: 'composite',
    ...(message ? { message } : {}),
    ...(record.errors ? { types: record.errors } : {}),
  };
};

export const registerCompositeRef = (
  record: CompositeDraftRecord,
  part: string,
  ref: Ref | null,
): void => {
  if (ref) {
    record.refs.set(part, ref);
    return;
  }

  record.refs.delete(part);
};
