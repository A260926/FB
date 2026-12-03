import type { ControllerFieldState } from './controller';
import type { FieldError } from './errors';
import type { FieldValues, InternalFieldName, Ref } from './fields';
import type { Control, RefCallBack, UseFormStateReturn } from './form';
import type { FieldPath, FieldPathValue } from './path';
import type { Noop } from './utils';
import type { RegisterOptions } from './validator';

/**
 * The state of a composite field's draft.
 *
 * - `value`: the draft decodes to a complete canonical value.
 * - `incomplete`: more input is required before a canonical value exists.
 * - `invalid`: a fragment (or several fragments) contains invalid input.
 */
export type CompositeDraftStatus = 'value' | 'incomplete' | 'invalid';

/**
 * An error produced by `decode` for an individual fragment.
 *
 * A plain string is treated as the fragment's message. An object is merged
 * into the fragment's `FieldError`.
 */
export type CompositePartError =
  | string
  | Partial<FieldError>
  | (Record<string, unknown> & { message?: string; type?: string });

/** Decode errors keyed by fragment name. */
export type CompositeDecodeErrors<TPart extends string = string> = Partial<
  Record<TPart, CompositePartError>
>;

/** A successful decode result; `value` is the canonical field value. */
export type CompositeDecodeValue<TValue> = {
  value: TValue;
  incomplete?: false;
  invalid?: false;
  errors?: undefined;
};

/** The fragments do not yet describe a complete canonical value. */
export type CompositeDecodeIncomplete = {
  incomplete: true;
  value?: undefined;
  invalid?: false;
  errors?: undefined;
};

/** The fragments contain invalid input. */
export type CompositeDecodeInvalid<TPart extends string = string> = {
  invalid: true;
  errors: CompositeDecodeErrors<TPart>;
  value?: undefined;
  incomplete?: false;
};

/** The synchronous result returned by a composite `decode` codec. */
export type CompositeDecodeResult<
  TValue,
  TPart extends string = string,
> =
  | CompositeDecodeValue<TValue>
  | CompositeDecodeIncomplete
  | CompositeDecodeInvalid<TPart>;

/**
 * The encoded fragment strings for a canonical value. An array is mapped to
 * the declared `parts` order; an object is read by fragment name.
 */
export type CompositeEncodedParts<TPart extends string = string> =
  | Partial<Record<TPart, string>>
  | readonly string[];

/** Render props for one fragment input. */
export type CompositePartRenderProps<TPart extends string = string> = {
  name: TPart;
  value: string;
  onChange: (...event: any[]) => void;
  onBlur: Noop;
  ref: RefCallBack;
};

/** Field state returned by a composite controller. */
export type CompositeControllerFieldState<TPart extends string = string> =
  ControllerFieldState & {
    draftStatus: CompositeDraftStatus;
    draftErrors?: CompositeDecodeErrors<TPart>;
  };

/**
 * Options accepted by `useCompositeController`.
 */
export type UseCompositeControllerProps<
  TFieldValues extends FieldValues = FieldValues,
  TName extends FieldPath<TFieldValues> = FieldPath<TFieldValues>,
  TPart extends string = string,
  TTransformedValues = TFieldValues,
  TValue = FieldPathValue<TFieldValues, TName>,
> = {
  name: TName;
  control?: Control<TFieldValues, any, TTransformedValues>;
  /**
   * Fragment names in display order. Must be non-empty and unique.
   */
  parts: readonly TPart[];
  /**
   * Synchronously turn a canonical value into fragment strings.
   */
  encode: (value: TValue) => CompositeEncodedParts<TPart>;
  /**
   * Synchronously decode fragment strings. Return `{ value }` when the draft
   * is complete, `{ incomplete: true }` while input is still missing, or
   * `{ invalid: true, errors }` with fragment-level errors.
   */
  decode: (
    parts: Record<TPart, string>,
  ) => CompositeDecodeResult<TValue, TPart>;
  rules?: Omit<
    RegisterOptions<TFieldValues, TName>,
    'valueAsNumber' | 'valueAsDate' | 'setValueAs' | 'disabled'
  >;
  shouldUnregister?: boolean;
  defaultValue?: TValue;
  disabled?: boolean;
  exact?: boolean;
};

/**
 * The value returned by `useCompositeController`.
 */
export type UseCompositeControllerReturn<
  TFieldValues extends FieldValues = FieldValues,
  TName extends FieldPath<TFieldValues> = FieldPath<TFieldValues>,
  TPart extends string = string,
  TValue = FieldPathValue<TFieldValues, TName>,
> = {
  /**
   * Fragment render props keyed by fragment name. Object key order follows
   * the declared `parts` order.
   */
  parts: Record<TPart, CompositePartRenderProps<TPart>>;
  /** Alias of `parts` for call sites that prefer a field-oriented name. */
  fields: Record<TPart, CompositePartRenderProps<TPart>>;
  /** Fragment render props in declared order. */
  partList: CompositePartRenderProps<TPart>[];
  field: {
    name: TName;
    value: TValue;
    onChange: (...event: any[]) => void;
    onBlur: Noop;
    ref: RefCallBack;
  };
  fieldState: CompositeControllerFieldState<TPart>;
  formState: UseFormStateReturn<TFieldValues>;
};

/**
 * Internal draft record attached to `control`. Exposed only for advanced
 * integrations; the record's shape is not part of the stable public API.
 */
export type CompositeDraftRecord = {
  name: InternalFieldName;
  order: string[];
  encode: (value: unknown) => CompositeEncodedParts;
  decode: (
    parts: Record<string, string>,
  ) => CompositeDecodeResult<unknown, string>;
  draft: Record<string, string>;
  status: CompositeDraftStatus;
  errors?: CompositeDecodeErrors;
  revision: number;
  encodedDefault?: Record<string, string>;
  defaultCanonical?: unknown;
  lastCanonical?: unknown;
  refs: Map<string, Ref>;
  fallbackRef: Ref;
  dirty: boolean;
};

/**
 * Internal API that a form control exposes so a composite hook can register
 * drafts, edit fragments, and read draft state synchronously.
 */
export type CompositeControlApi = {
  ensure: (config: {
    name: InternalFieldName;
    parts: readonly string[];
    encode: (value: unknown) => CompositeEncodedParts;
    decode: (
      parts: Record<string, string>,
    ) => CompositeDecodeResult<unknown, string>;
    defaultValue?: unknown;
  }) => CompositeDraftRecord;
  record: (name: InternalFieldName) => CompositeDraftRecord | undefined;
  setPart: (
    name: InternalFieldName,
    part: string,
    value: string,
    eventType?: string,
  ) => void;
  blurPart: (name: InternalFieldName, part: string) => void;
  registerRef: (name: InternalFieldName, part: string, ref: Ref | null) => void;
  subscribe: (observer: {
    next: (payload: { name?: InternalFieldName; revision: number }) => void;
  }) => { unsubscribe: () => void };
};
