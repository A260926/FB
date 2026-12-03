import React from 'react';

import { EVENTS } from './constants';
import type {
  CompositeControllerFieldState,
  CompositeDecodeResult,
  CompositeDraftRecord,
  CompositeEncodedParts,
  CompositePartRenderProps,
  FieldPath,
  FieldPathValue,
  FieldValues,
  Ref,
  RefCallBack,
  UseCompositeControllerProps,
  UseCompositeControllerReturn,
} from './types';
import get from './utils/get';
import isFunction from './utils/isFunction';
import isObject from './utils/isObject';
import set from './utils/set';
import { useFormControlContext } from './useFormControlContext';
import { useFormState } from './useFormState';

const noopRef: RefCallBack = () => undefined;

const toDraftString = (value: unknown): string =>
  value === undefined || value === null ? '' : String(value);

type TargetEvent = {
  target: { value?: unknown; checked?: boolean; type?: string };
};

const hasTarget = (event: unknown): event is TargetEvent =>
  !!event &&
  typeof event === 'object' &&
  'target' in event &&
  isObject((event as TargetEvent).target);

const readEventValue = (event: TargetEvent) =>
  event.target.type === 'checkbox' ? event.target.checked : event.target.value;

const proxyRef = (element: unknown): Ref => {
  const target = element as {
    focus?: () => void;
    select?: () => void;
    setCustomValidity?: (message: string) => void;
    reportValidity?: () => void;
  };

  return {
    focus: () => isFunction(target.focus) && target.focus(),
    select: () => isFunction(target.select) && target.select(),
    setCustomValidity: (message: string) =>
      isFunction(target.setCustomValidity) &&
      target.setCustomValidity(message),
    reportValidity: () =>
      isFunction(target.reportValidity) && target.reportValidity(),
  } as Ref;
};

/**
 * A controller for fields whose value is composed from several synchronized
 * input fragments (dates, amount ranges, and similar widgets).
 *
 * Partial fragment input is a draft owned by the form control, so it takes
 * part in `isDirty`/`dirtyFields` and `touchedFields`, and `trigger` /
 * `handleSubmit` fail while it is `incomplete` or `invalid`. `getValues` and
 * `watch` only ever see the latest complete canonical value produced by
 * `decode`; fragment strings are never written into form values.
 *
 * `encode`/`decode` are synchronous and must be plain data transforms. If a
 * codec throws, the error propagates to the caller and the draft, values and
 * form state are left as they were before the call.
 *
 * @example
 * ```tsx
 * const { parts } = useCompositeController({
 *   control,
 *   name: 'birthday',
 *   parts: ['year', 'month', 'day'] as const,
 *   encode: (value) => (value ? value.split('-') : ['', '', '']),
 *   decode: ({ year, month, day }) =>
 *     year && month && day
 *       ? { value: `${year}-${month}-${day}` }
 *       : { incomplete: true },
 * });
 *
 * <input {...parts.year} />
 * <input {...parts.month} />
 * <input {...parts.day} />
 * ```
 */
export function useCompositeController<
  TFieldValues extends FieldValues = FieldValues,
  TName extends FieldPath<TFieldValues> = FieldPath<TFieldValues>,
  TPart extends string = string,
  TTransformedValues = TFieldValues,
  TValue = FieldPathValue<TFieldValues, TName>,
>(
  props: UseCompositeControllerProps<
    TFieldValues,
    TName,
    TPart,
    TTransformedValues,
    TValue
  >,
): UseCompositeControllerReturn<TFieldValues, TName, TPart, TValue> {
  const formControl = useFormControlContext<
    TFieldValues,
    unknown,
    TTransformedValues
  >();

  const {
    name,
    control = formControl,
    parts: declaredParts,
    encode,
    decode,
    rules,
    shouldUnregister,
    defaultValue,
    disabled,
    exact = true,
  } = props;

  const order = React.useMemo(
    () => [...declaredParts],
    // A stable identity key is enough; re-registration is keyed on it below.
    // eslint-disable-next-line react-hooks/exhaustive-deps
    [declaredParts.join('\u0000')],
  );

  const composite = control._composite;

  if (!composite) {
    throw new TypeError(
      'useCompositeController requires a control created by useForm',
    );
  }

  const _encode = React.useRef(encode);
  const _decode = React.useRef(decode);
  _encode.current = encode;
  _decode.current = decode;

  const [version, setVersion] = React.useState(0);

  const formState = useFormState({ control, name, exact });

  const registerComposite = React.useCallback(() => {
    composite.ensure({
      name: name as string,
      parts: order,
      encode: (canonical: unknown) =>
        _encode.current(canonical as TValue) as CompositeEncodedParts,
      decode: (drafted: Record<string, string>) =>
        _decode.current(drafted as Record<string, TPart>) as CompositeDecodeResult<
          unknown,
          string
        >,
      defaultValue,
    });
  }, [composite, name, order, defaultValue]);

  const registerField = React.useCallback(() => {
    const existing = get(control._fields, name as string) as
      | { _f?: Record<string, unknown> }
      | undefined;

    set(control._fields, name as string, {
      ...(existing || {}),
      _f: {
        ...((existing && existing._f) || { ref: { name } }),
        name: name as string,
        mount: true,
        ...rules,
        ...(typeof disabled === 'boolean' ? { disabled } : {}),
      },
    });
    control._names.mount.add(name as string);
  }, [control, name, rules, disabled]);

  React.useEffect(() => {
    registerComposite();
    registerField();

    const unsubscribe = composite.subscribe({
      next: (payload) => {
        if (payload.name === name || payload.name === undefined) {
          setVersion((current) => current + 1);
        }
      },
    });

    return () => {
      unsubscribe.unsubscribe();

      if (control._options.shouldUnregister || shouldUnregister) {
        control.unregister(name as FieldPath<TFieldValues>);
      } else {
        const field = get(control._fields, name as string) as
          | { _f?: { mount?: boolean } }
          | undefined;
        if (field && field._f) {
          field._f.mount = false;
        }
      }
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [control, name, order, shouldUnregister]);

  React.useEffect(() => {
    registerComposite();
  }, [registerComposite]);

  // First render must already expose the encoded default fragments rather
  // than an empty draft, so register synchronously before reading the record.
  if (!composite.record(name as string)) {
    composite.ensure({
      name: name as string,
      parts: order,
      encode: (canonical: unknown) =>
        _encode.current(canonical as TValue) as CompositeEncodedParts,
      decode: (drafted: Record<string, string>) =>
        _decode.current(drafted as Record<string, TPart>) as CompositeDecodeResult<
          unknown,
          string
        >,
      defaultValue,
    });
  }

  const record: CompositeDraftRecord | undefined = composite.record(
    name as string,
  );

  const draft = record ? record.draft : {};

  const partsResult = React.useMemo(() => {
    const result = {} as Record<TPart, CompositePartRenderProps<TPart>>;

    for (const part of order) {
      result[part] = {
        name: part,
        value: toDraftString(draft[part]),
        onChange: (event: unknown) => {
          const next = hasTarget(event) ? readEventValue(event) : event;
          composite.setPart(
            name as string,
            part,
            toDraftString(next),
            EVENTS.CHANGE,
          );
        },
        onBlur: () => {
          composite.blurPart(name as string, part);
        },
        ref: (element: unknown) => {
          composite.registerRef(
            name as string,
            part,
            element ? proxyRef(element) : null,
          );
        },
      };
    }

    return result;
  }, [composite, draft, name, order]);

  const partList = React.useMemo(
    () => order.map((part) => partsResult[part]),
    [order, partsResult],
  );

  const fieldValue = get(
    control._formValues,
    name,
    get(control._defaultValues, name, defaultValue),
  ) as TValue;

  const fieldState = React.useMemo(
    () =>
      ({
        invalid: !!get(formState.errors, name),
        isDirty: !!get(formState.dirtyFields, name) || !!record?.dirty,
        isTouched: !!get(formState.touchedFields, name),
        isValidating: !!get(formState.validatingFields, name),
        error: get(formState.errors, name),
        draftStatus: record ? record.status : 'value',
        draftErrors: record?.errors,
      }) as CompositeControllerFieldState<TPart>,
    [formState, name, record, version],
  );

  const onFieldChange = React.useCallback(
    (event: unknown) => {
      const canonical = hasTarget(event) ? readEventValue(event) : event;
      control.setValue(name as FieldPath<TFieldValues>, canonical as TValue);
    },
    [control, name],
  );

  const onFieldBlur = React.useCallback(() => {
    composite.blurPart(name as string, order[0]);
  }, [composite, name, order]);

  const field = React.useMemo(
    () => ({
      name,
      value: fieldValue,
      ...(typeof disabled === 'boolean' ? { disabled } : {}),
      onChange: onFieldChange,
      onBlur: onFieldBlur,
      ref: noopRef,
    }),
    [name, fieldValue, disabled, onFieldChange, onFieldBlur],
  );

  return React.useMemo(
    () => ({
      parts: partsResult,
      fields: partsResult,
      partList,
      field,
      fieldState,
      formState,
    }),
    [partsResult, partList, field, fieldState, formState],
  );
}
