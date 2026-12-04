import getIn from "./structure/getIn";
import setIn from "./structure/setIn";
import toPath from "./structure/toPath";
import publishFieldState from "./publishFieldState";
import filterFieldState from "./filterFieldState";
import filterFormState from "./filterFormState";
import memoize from "./memoize";
import isPromise from "./isPromise";
import shallowEqual from "./shallowEqual";
import {
  ChangeValue,
  Config,
  ConfigKey,
  EditSession,
  EditCommitResult,
  FieldConfig,
  FieldState,
  FieldSubscriber,
  FieldSubscription,
  FormApi,
  FormState,
  FormSubscriber,
  FormSubscription,
  InternalFieldState,
  InternalFormState,
  IsEqual,
  MutableState,
  RenameField,
  Subscriber,
  Subscribers,
  Subscription,
  Unsubscribe,
  StateFilter,
  AnyObject,
  DebugFunction,
  ValidationErrors,
} from "./types";
import { FORM_ERROR, ARRAY_ERROR } from "./constants";
export { version } from "./version";

export const configOptions: ConfigKey[] = [
  "debug",
  "initialValues",
  "keepDirtyOnReinitialize",
  "mutators",
  "onSubmit",
  "validate",
  "validateOnBlur",
  "callbackScheduler",
  "ignoreUnregister",
];

const tripleEquals: IsEqual = (a: any, b: any): boolean => a === b;

type InternalState<
  FormValues extends Record<string, any> = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> = {
  subscribers: Subscribers<FormState<FormValues, InitialFormValues>>,
  lastFormState?: FormState<FormValues, InitialFormValues>,
  fields: {
    [key: string]: InternalFieldState,
  },
  fieldSubscribers: { [key: string]: Subscribers<FieldState> },
  formState: InternalFormState<FormValues>,
} & MutableState<FormValues, InitialFormValues>;

const hasAnyError = (errors: AnyObject): boolean => {
  return Object.keys(errors).some((key) => {
    const value = errors[key];

    if (value && typeof value === "object" && !(value instanceof Error)) {
      return hasAnyError(value);
    }

    return typeof value !== "undefined";
  });
};

/**
 * Produces a deep copy of plain objects/arrays. Nonplain values (dates,
 * functions, class instances, etc.) are preserved by reference. Used to keep
 * an edit session's temporary values from sharing mutable state with the
 * underlying form.
 */
const deepClone = (value: any, seen: Map<any, any> = new Map()): any => {
  if (value === null || typeof value !== "object") {
    return value;
  }
  if (value instanceof Date) {
    return new Date(value.getTime());
  }
  if (value instanceof RegExp) {
    return value;
  }
  if (seen.has(value)) {
    return seen.get(value);
  }
  if (Array.isArray(value)) {
    const copy: any[] = [];
    seen.set(value, copy);
    value.forEach((item, index) => {
      copy[index] = deepClone(item, seen);
    });
    // Preserve non-index properties such as ARRAY_ERROR.
    Object.keys(value).forEach((key) => {
      if (isNaN(Number(key))) {
        copy[key] = deepClone((value as any)[key], seen);
      }
    });
    return copy;
  }
  const prototype = Object.getPrototypeOf(value);
  if (prototype !== Object.prototype && prototype !== null) {
    return value;
  }
  const copy: AnyObject = Object.create(prototype);
  seen.set(value, copy);
  Object.keys(value).forEach((key) => {
    copy[key] = deepClone(value[key], seen);
  });
  return copy;
};

function convertToExternalFormState<
  FormValues extends Record<string, any> = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
>({
  active,
  dirtySinceLastSubmit,
  modifiedSinceLastSubmit,
  error,
  errors,
  initialValues,
  pristine,
  submitting,
  submitFailed,
  submitSucceeded,
  submitError,
  submitErrors,
  valid,
  validating,
  values,
}: InternalFormState<FormValues>): FormState<FormValues, InitialFormValues> {
  return {
    active: active as keyof FormValues | undefined,
    dirty: !pristine,
    dirtySinceLastSubmit,
    modifiedSinceLastSubmit,
    error,
    errors,
    hasSubmitErrors: !!(
      submitError ||
      (submitErrors && hasAnyError(submitErrors))
    ),
    hasValidationErrors: !!(error || (errors && hasAnyError(errors))),
    invalid: !valid,
    initialValues: initialValues as InitialFormValues | undefined,
    pristine,
    submitting,
    submitFailed,
    submitSucceeded,
    submitError,
    submitErrors,
    valid,
    validating: validating > 0,
    values,
  };
}

function notifySubscriber<T extends Record<string, any>>(
  subscriber: Subscriber<T>,
  subscription: Subscription,
  state: T,
  lastState: T | undefined,
  filter: StateFilter<T>,
  force: boolean
): boolean {
  const notification = filter(state, lastState, subscription, force);
  if (notification) {
    subscriber(notification);
    return true;
  }
  return false;
}

function notify<T extends Record<string, any>>(
  { entries }: Subscribers<T>,
  state: T,
  lastState: T,
  filter: StateFilter<T>,
  force?: boolean,
): void {
  Object.keys(entries).forEach((key) => {
    const entry = entries[Number(key)];
    // istanbul ignore next
    if (entry) {
      const { subscription, subscriber, notified } = entry;
      if (
        notifySubscriber(
          subscriber,
          subscription,
          state,
          lastState,
          filter,
          force || !notified,
        )
      ) {
        entry.notified = true;
      }
    }
  });
}

function createForm<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
>(config: Config<FormValues, InitialFormValues>): FormApi<FormValues, InitialFormValues> {
  if (!config) {
    throw new Error("No config specified");
  }
  let {
    debug,
    destroyOnUnregister,
    keepDirtyOnReinitialize,
    initialValues,
    mutators,
    onSubmit,
    validate,
    validateOnBlur,
    callbackScheduler,
    ignoreUnregister,
  } = config;
  if (!onSubmit) {
    throw new Error("No onSubmit function specified");
  }

  const state: InternalState<FormValues, InitialFormValues> = {
    subscribers: { index: 0, entries: {} },
    fieldSubscribers: Object.create(null),
    fields: Object.create(null),
    formState: {
      asyncErrors: {},
      dirtySinceLastSubmit: false,
      modifiedSinceLastSubmit: false,
      errors: {},
      initialValues: initialValues && { ...initialValues } as InitialFormValues,

      pristine: true,
      submitting: false,
      submitFailed: false,
      submitSucceeded: false,
      resetWhileSubmitting: false,
      valid: true,
      validating: 0,
      values: (initialValues ? { ...initialValues } : {}) as FormValues,
    },
    lastFormState: undefined,
  };
  let inBatch = 0;
  let validationPaused = false;
  let validationBlocked = false;
  let preventNotificationWhileValidationPaused = false;
  let nextAsyncValidationKey = 0;
  let nextFieldInstanceId = 0;
  // Monotonic counter bumped whenever the form's values change. Used by edit
  // sessions to detect external changes that happened while a commit's
  // asynchronous validation was in flight.
  let valuesVersion = 0;
  const bumpValuesVersion = () => {
    valuesVersion++;
  };
  // The single active edit session, if any. Only one session may be open at a
  // time; nested sessions are not supported.
  let activeEditSession: { close: () => void; token?: object } | undefined;
  const asyncValidationPromises: { [key: number]: Promise<any> } = {};
  const pendingAsyncCallbacks: (() => void)[] = [];
  let asyncCallbacksScheduled = false;
  const clearAsyncValidationPromise = (key: number) => (result: any) => {
    delete asyncValidationPromises[key];
    return result;
  };

  const scheduleAsyncCallbacks = () => {
    if (!asyncCallbacksScheduled && pendingAsyncCallbacks.length > 0) {
      asyncCallbacksScheduled = true;
      const scheduler = callbackScheduler || ((callback) => setTimeout(callback, 0));
      scheduler(() => {
        const callbacks = [...pendingAsyncCallbacks];
        pendingAsyncCallbacks.length = 0;
        asyncCallbacksScheduled = false;
        callbacks.forEach(callback => callback());
      });
    }
  };

  const executeCallback = (callback: () => void, isAsync: boolean) => {
    if (isAsync) {
      pendingAsyncCallbacks.push(callback);
      scheduleAsyncCallbacks();
    } else {
      callback();
    }
  };

  const changeValue: ChangeValue<FormValues, InitialFormValues> = (state, name, mutate) => {
    const before = getIn(state.formState.values as object, name);
    const after = mutate(before);
    state.formState.values = (setIn(state.formState.values as object, name, after) || {}) as FormValues;
    bumpValuesVersion();
  };
  const renameField: RenameField<FormValues, InitialFormValues> = (state, from, to) => {
    if (state.fields[from]) {
      state.fields = Object.assign(Object.create(null), state.fields, {
        [to]: {
          ...state.fields[from],
          name: to,
          // rebind event handlers
          blur: () => api.blur(to as keyof FormValues),
          change: (value) => api.change(to as keyof FormValues, value),
          focus: () => api.focus(to as keyof FormValues),
          lastFieldState: undefined,
        },
      });
      delete state.fields[from];
      state.fieldSubscribers = Object.assign(Object.create(null), state.fieldSubscribers, {
        [to]: state.fieldSubscribers[from],
      });
      delete state.fieldSubscribers[from];
      const value = getIn(state.formState.values as object, from);
      state.formState.values =
        (setIn(state.formState.values as object, from, undefined) || {}) as FormValues;
      state.formState.values = (setIn(state.formState.values as object, to, value) || {}) as FormValues;
      delete state.lastFormState;
      bumpValuesVersion();
    }
  };

  // bind state to mutators
  const getMutatorApi = (key: string) => (...args: any[]) => {
    // istanbul ignore next
    if (mutators) {
      // ^^ causes branch coverage warning, but needed to appease the Flow gods
      const mutatableState: MutableState<FormValues, InitialFormValues> = {
        formState: state.formState,
        fields: state.fields,
        fieldSubscribers: state.fieldSubscribers,
        lastFormState: state.lastFormState,
      };
      const returnValue = mutators[key](args, mutatableState, {
        changeValue,
        getIn,
        renameField,
        resetFieldState: api.resetFieldState as (name: string) => void,
        setIn,
        shallowEqual,
      });
      state.formState = mutatableState.formState;
      state.fields = mutatableState.fields;
      state.fieldSubscribers = mutatableState.fieldSubscribers;
      state.lastFormState = mutatableState.lastFormState;
      runValidation(undefined, () => {
        notifyFieldListeners(undefined);
        notifyFormListeners();
      });
      return returnValue;
    }
  };

  const mutatorsApi = mutators
    ? Object.keys(mutators).reduce((result, key) => {
      result[key] = getMutatorApi(key);
      return result;
    }, {})
    : {};

  const runRecordLevelValidation = (
    setErrors: (errors: AnyObject, isAsync: boolean) => void,
  ): Promise<any>[] => {
    const promises = [];
    if (validate) {
      const errorsOrPromise = validate({ ...state.formState.values }); // clone to avoid writing
      if (isPromise(errorsOrPromise)) {
        promises.push(
          errorsOrPromise.then((errors: any) => setErrors(errors, true)),
        );
      } else {
        setErrors(errorsOrPromise, false);
      }
    }
    return promises;
  };

  const getValidators = (field: InternalFieldState) => {
    if (!field || !field.validators) {
      return [];
    }
    return Object.keys(field.validators).reduce((result, index) => {
      const validator = field.validators[Number(index)]();
      if (validator) {
        result.push(validator);
      }
      return result;
    }, []);
  };

  const runFieldLevelValidation = (
    field: InternalFieldState,
    setError: (error: any | undefined) => void,
  ): Promise<any>[] => {
    const promises = [];
    const validators = getValidators(field);
    if (validators.length) {
      let error: any;
      // Bump validation key once per validation run (all validators share same key)
      field.asyncValidationKey++;
      const fieldValidationKey = field.asyncValidationKey;
      validators.forEach((validator) => {
        const errorOrPromise = validator(
          getIn(state.formState.values as object, field.name),
          state.formState.values,
          validator.length === 0 || validator.length === 3
            ? publishFieldState(state.formState, field)
            : undefined,
        );

        if (errorOrPromise && isPromise(errorOrPromise)) {
          // Track async validation with per-field counter
          field.asyncValidationCount++;
          field.validating = true;
          const fieldInstanceId = field.instanceId; // Capture stable instance ID
          const promise = errorOrPromise.then((error) => {
            const currentField = state.fields[field.name];
            // Only mutate if the field instance is still the same (check stable instanceId)
            if (currentField && currentField.instanceId === fieldInstanceId) {
              // Decrement async validation counter (guard against underflow)
              if (currentField.asyncValidationCount > 0) {
                currentField.asyncValidationCount--;
              }
              // Only set validating=false if all async validations for this field are complete
              if (currentField.asyncValidationCount === 0) {
                currentField.validating = false;
              }
              // Only apply error if this validation hasn't been superseded by a newer one
              if (fieldValidationKey === currentField.asyncValidationKey) {
                setError(error);
              }
            }
          }); // errors must be resolved, not rejected
          promises.push(promise);
        } else if (!error) {
          // first registered validator wins
          error = errorOrPromise;
        }
      });
      setError(error);
    }
    return promises;
  };

  const runValidation = (fieldChanged: string | undefined, callback: () => void) => {
    if (validationPaused) {
      validationBlocked = true;
      callback();
      return;
    }

    const { fields, formState } = state;
    const safeFields = { ...fields };
    let fieldKeys = Object.keys(safeFields);
    if (
      !validate &&
      !fieldKeys.some((key) => getValidators(safeFields[key]).length)
    ) {
      callback();
      return; // no validation rules
    }

    // pare down field keys to actually validate
    let limitedFieldLevelValidation = false;
    if (fieldChanged) {
      const changedField = safeFields[fieldChanged];
      if (changedField) {
        const { validateFields } = changedField;
        if (validateFields) {
          limitedFieldLevelValidation = true;
          fieldKeys = validateFields.length
            ? validateFields.concat(fieldChanged)
            : [fieldChanged];
        }
      }
    }

    let recordLevelErrors: AnyObject = {};
    let asyncRecordLevelErrors: AnyObject = {};
    const fieldLevelErrors: Record<string, any> = {};

    const promises = [
      ...runRecordLevelValidation((errors, wasAsync: boolean) => {
        if (wasAsync) {
          asyncRecordLevelErrors = errors || {};
        } else {
          recordLevelErrors = errors || {};
        }
      }),
      ...fieldKeys.reduce(
        (result, name) =>
          result.concat(
            runFieldLevelValidation(fields[name], (error: any) => {
              fieldLevelErrors[name] = error;
            }),
          ),
        [],
      ),
    ];

    const hasAsyncValidations = promises.length > 0;
    const asyncValidationPromiseKey = ++nextAsyncValidationKey;
    const promise = Promise.all(promises)
      .then(clearAsyncValidationPromise(asyncValidationPromiseKey))
      .catch((error) => {
        // Clear the promise even on rejection to prevent infinite loop (#166)
        clearAsyncValidationPromise(asyncValidationPromiseKey)(undefined);
        throw error;
      });

    // backwards-compat: add promise to submit-blocking promises iff there are any promises to await
    if (hasAsyncValidations) {
      asyncValidationPromises[asyncValidationPromiseKey] = promise;
    }

    const processErrors = (afterAsync: boolean) => {
      let merged = {
        ...(limitedFieldLevelValidation ? formState.errors : {}),
        ...recordLevelErrors,
        ...(afterAsync
          ? asyncRecordLevelErrors // new async errors
          : formState.asyncErrors), // previous async errors
      };
      const forEachError = (fn: (name: string, error: any) => void) => {
        fieldKeys.forEach((name) => {
          if (fields[name]) {
            // make sure field is still registered
            // field-level errors take precedent over record-level errors
            const recordLevelError = getIn(recordLevelErrors, name);
            const asyncRecordLevelError = afterAsync ? getIn(asyncRecordLevelErrors, name) : undefined;
            const errorFromParent = getIn(merged, name);
            const hasFieldLevelValidation = getValidators(safeFields[name])
              .length;
            const fieldLevelError = fieldLevelErrors[name];
            fn(
              name,
              (hasFieldLevelValidation && fieldLevelError) ||
              (validate && (asyncRecordLevelError || recordLevelError)) ||
              (!recordLevelError && !limitedFieldLevelValidation
                ? errorFromParent
                : undefined),
            );
          }
        });
      };
      forEachError((name, error) => {
        merged = setIn(merged, name, error) || {};
      });
      forEachError((name, error) => {
        if (error && error[ARRAY_ERROR]) {
          const existing = getIn(merged, name);
          const copy: any = [...existing];
          copy[ARRAY_ERROR] = error[ARRAY_ERROR];
          merged = setIn(merged, name, copy);
        }
      });
      if (!shallowEqual(formState.errors, merged)) {
        formState.errors = merged;
      }
      if (afterAsync) {
        formState.asyncErrors = asyncRecordLevelErrors;
      }
      formState.error = recordLevelErrors[FORM_ERROR];
    };

    if (hasAsyncValidations) {
      // async validations are running, ensure validating is true before notifying
      state.formState.validating++;
      callback();
    }

    // process sync errors
    processErrors(false);
    // sync errors have been set. notify listeners while we wait for others
    callback();

    if (hasAsyncValidations) {
      const afterPromise = () => {
        state.formState.validating--;
        callback();
        // field async validation may affect formState validating
        // so force notifyFormListeners if validating is still 0 after callback finished
        // and lastFormState validating is true
        if (state.formState.validating === 0 && state.lastFormState.validating) {
          notifyFormListeners();
        }
      };

      promise
        .then(() => {
          if (nextAsyncValidationKey > asyncValidationPromiseKey) {
            // if this async validator has been superseded by another, ignore its results
            return;
          }

          processErrors(true);
        })
        .then(afterPromise, afterPromise);
    }
  };

  const notifyFieldListeners = (name: string | undefined) => {
    if (inBatch) {
      return;
    }
    const { fields, fieldSubscribers, formState } = state;
    const safeFields = { ...fields };
    const notifyField = (name: string | undefined) => {
      const field = safeFields[name];
      const fieldState = publishFieldState(formState, field);
      const { lastFieldState } = field;
      field.lastFieldState = fieldState;
      const fieldSubscriber = fieldSubscribers[name];
      if (fieldSubscriber) {
        notify(
          fieldSubscriber,
          fieldState,
          lastFieldState,
          filterFieldState,
          lastFieldState === undefined,
        );
      }
    };
    if (name) {
      notifyField(name);
    } else {
      Object.keys(safeFields).forEach(notifyField);
    }
  };

  const markAllFieldsTouched = (): void => {
    Object.keys(state.fields).forEach((key) => {
      state.fields[key].touched = true;
    });
  };

  const hasSyncErrors = () =>
    !!(state.formState.error || hasAnyError(state.formState.errors));

  const calculateNextFormState = (): FormState<FormValues, InitialFormValues> => {
    const { fields, formState, lastFormState } = state;
    const safeFields = { ...fields };
    const safeFieldKeys = Object.keys(safeFields);

    // calculate dirty/pristine
    let foundDirty = false;
    const dirtyFields = safeFieldKeys.reduce((result, key) => {
      const dirty = !safeFields[key].isEqual(
        getIn(formState.values as Record<string, any>, key),
        getIn(formState.initialValues as Record<string, any> || {}, key),
      );
      if (dirty) {
        foundDirty = true;
        result[key] = true;
      }
      return result;
    }, {});

    // FIX #487: For unregistered fields, check if their values differ from initialValues
    // This handles cases like FieldArray where the array itself isn't registered
    if (!foundDirty) {
      // Dedupe keys using Set to avoid duplicate checks
      const allKeys = new Set([
        ...Object.keys(formState.values || {}),
        ...Object.keys(formState.initialValues || {})
      ]);
      for (const key of allKeys) {
        if (!safeFields[key]) {
          const currentValue = (formState.values as any)?.[key];
          const initialValue = (formState.initialValues as any)?.[key];
          if (!shallowEqual(currentValue, initialValue)) {
            foundDirty = true;
            break;
          }
        }
      }
    }
    const dirtyFieldsSinceLastSubmit = safeFieldKeys.reduce((result, key) => {
      // istanbul ignore next
      const nonNullLastSubmittedValues = formState.lastSubmittedValues || {}; // || {} is for flow, but causes branch coverage complaint
      if (
        !safeFields[key].isEqual(
          getIn(formState.values as Record<string, any>, key),
          getIn(nonNullLastSubmittedValues, key),
        )
      ) {
        result[key] = true;
      }
      return result;
    }, {});
    formState.pristine = !foundDirty;
    formState.dirtySinceLastSubmit = !!(
      formState.lastSubmittedValues &&
      Object.values(dirtyFieldsSinceLastSubmit).some((value) => value)
    );
    formState.modifiedSinceLastSubmit = !!(
      formState.lastSubmittedValues &&
      // Object.values would treat values as mixed (facebook/flow#2221)
      Object.keys(safeFields).some(
        (value) => safeFields[value].modifiedSinceLastSubmit,
      )
    );

    formState.valid =
      !formState.error &&
      !formState.submitError &&
      !hasAnyError(formState.errors) &&
      !(formState.submitErrors && hasAnyError(formState.submitErrors));
    const nextFormState = convertToExternalFormState(formState) as FormState<FormValues, InitialFormValues>;
    const { modified, touched, visited } = safeFieldKeys.reduce(
      (result, key) => {
        result.modified[key] = safeFields[key].modified;
        result.touched[key] = safeFields[key].touched;
        result.visited[key] = safeFields[key].visited;
        return result;
      },
      { modified: {}, touched: {}, visited: {} },
    );
    nextFormState.dirtyFields =
      lastFormState && shallowEqual(lastFormState.dirtyFields, dirtyFields)
        ? lastFormState.dirtyFields
        : dirtyFields;
    nextFormState.dirtyFieldsSinceLastSubmit =
      lastFormState &&
        shallowEqual(
          lastFormState.dirtyFieldsSinceLastSubmit,
          dirtyFieldsSinceLastSubmit,
        )
        ? lastFormState.dirtyFieldsSinceLastSubmit
        : dirtyFieldsSinceLastSubmit;
    nextFormState.modified =
      lastFormState && shallowEqual(lastFormState.modified, modified)
        ? lastFormState.modified
        : modified;
    nextFormState.touched =
      lastFormState && shallowEqual(lastFormState.touched, touched)
        ? lastFormState.touched
        : touched;
    nextFormState.visited =
      lastFormState && shallowEqual(lastFormState.visited, visited)
        ? lastFormState.visited
        : visited;
    return lastFormState && shallowEqual(lastFormState, nextFormState)
      ? lastFormState
      : nextFormState;
  };

  const callDebug = () =>
    debug &&
    process.env.NODE_ENV !== "production" &&
    debug(
      calculateNextFormState(),
      Object.keys(state.fields).reduce((result, key: string) => {
        result[key] = state.fields[key];
        return result;
      }, {}),
    );

  let notifying: boolean = false;
  let scheduleNotification: boolean = false;
  const notifyFormListeners = () => {
    if (notifying) {
      scheduleNotification = true;
    } else {
      notifying = true;
      callDebug();
      if (
        !inBatch &&
        !(validationPaused && preventNotificationWhileValidationPaused)
      ) {
        const { lastFormState } = state;
        const nextFormState = calculateNextFormState();
        if (nextFormState !== lastFormState) {
          state.lastFormState = nextFormState;
          notify(
            state.subscribers,
            nextFormState,
            lastFormState,
            filterFormState,
          );
        }
      }
      notifying = false;
      if (scheduleNotification) {
        scheduleNotification = false;
        notifyFormListeners();
      }
    }
  };

  const beforeSubmit = (): boolean =>
    Object.keys(state.fields).some(
      (name) =>
        state.fields[name].beforeSubmit &&
        state.fields[name].beforeSubmit() === false,
    );

  const afterSubmit = (): void =>
    Object.keys(state.fields).forEach(
      (name) =>
        state.fields[name].afterSubmit && state.fields[name].afterSubmit(),
    );

  const resetModifiedAfterSubmit = (): void =>
    Object.keys(state.fields).forEach(
      (key) => (state.fields[key].modifiedSinceLastSubmit = false),
    );

  // generate initial errors
  runValidation(undefined, () => {
    notifyFormListeners();
  });

  const api: FormApi<FormValues, InitialFormValues> = {
    batch: (fn: () => void) => {
      inBatch++;
      fn();
      inBatch--;
      notifyFieldListeners(undefined);
      notifyFormListeners();
    },

    beginEdit: (
      names: readonly string[],
    ): EditSession<FormValues, InitialFormValues> => {
      if (activeEditSession) {
        throw new Error(
          "An edit session is already active on this form. Nested edit sessions are not supported.",
        );
      }
      if (!Array.isArray(names)) {
        throw new Error("beginEdit() expects an array of field paths.");
      }

      const paths = names.map((name) => String(name));
      paths.forEach((name, index) => {
        const nameSegments = toPath(name);
        paths.forEach((other, otherIndex) => {
          if (index === otherIndex) {
            return;
          }
          if (other === name) {
            throw new Error(`Duplicate edit path "${name}".`);
          }
          const otherSegments = toPath(other);
          if (
            otherSegments.length > nameSegments.length &&
            nameSegments.every((segment, i) => otherSegments[i] === segment)
          ) {
            throw new Error(
              `Edit path "${other}" is nested within "${name}". Edit paths must not contain one another.`,
            );
          }
        });
      });

      // A shallow snapshot that keeps the main form's object identities, so
      // conflict detection can compare values with Object.is.
      const openValues = {
        ...(state.formState.values as object),
      } as FormValues;
      // A deep copy seeds the private form; temporary edits can therefore
      // never mutate data still referenced by the main form.
      const privateInitialValues = deepClone(openValues) as InitialFormValues;

      const token = {};
      let closed = false;
      let editVersion = 0;
      let pendingResolve:
        | ((result: EditCommitResult<FormValues>) => void)
        | undefined;

      // Paths whose values were actually changed through this session.
      const modifiedPaths = new Set<string>();

      const closeSession = () => {
        closed = true;
        if (activeEditSession && (activeEditSession as any).token === token) {
          activeEditSession = undefined;
        }
      };

      const assertOpen = () => {
        if (closed) {
          throw new Error("This edit session has been closed.");
        }
      };

      // The editable path that contains `name`, if any. `names` are mutually
      // exclusive, so at most one path can match.
      const editablePathFor = (name: string): string | undefined => {
        if (typeof name !== "string" || !name.length) {
          return undefined;
        }
        const segments = toPath(name);
        return paths.find((path) => {
          const pathSegments = toPath(path);
          return (
            pathSegments.length <= segments.length &&
            pathSegments.every((segment, i) => segments[i] === segment)
          );
        });
      };

      // A private form isolates temporary values, field metadata,
      // subscriptions, validation and notification from the main form.
      const sessionForm = createForm<FormValues, InitialFormValues>({
        initialValues: privateInitialValues,
        validate,
        onSubmit: () => undefined,
        callbackScheduler,
      });

      // Restrict edits to the declared paths and remember which ones were
      // actually modified. The actual field name is recorded (not merely the
      // declared root path) so that commits preserve external changes to
      // sibling paths inside the same editable subtree.
      const originalChange = sessionForm.change;
      const guardedChange = (name: any, value?: any) => {
        assertOpen();
        const path = editablePathFor(name as string);
        if (!path) {
          throw new Error(
            `Field "${String(
              name,
            )}" cannot be edited in this session. Editable paths: ${paths.join(", ")}.`,
          );
        }
        const before = sessionForm.getState().values;
        originalChange(name, value);
        const after = sessionForm.getState().values;
        if (after !== before) {
          modifiedPaths.add(String(name));
          editVersion++;
        }
      };
      (sessionForm as any).change = guardedChange;

      // Field bindings must honour the same path restriction: a field's
      // `change` handler is otherwise bound to the private form's internal
      // (unguarded) `change`.
      const patchFieldState = (
        fieldState: FieldState | undefined,
        name: string,
      ) =>
        fieldState
          ? Object.assign({}, fieldState, {
              change: (value: any) => guardedChange(name, value),
            })
          : fieldState;
      const originalRegisterField = sessionForm.registerField;
      (sessionForm as any).registerField = (
        name: any,
        subscriber: any,
        subscription: any,
        fieldConfig?: any,
      ) =>
        originalRegisterField(
          name,
          (fieldState: FieldState) =>
            subscriber(patchFieldState(fieldState, name as string)),
          subscription,
          fieldConfig,
        );

      const originalGetFieldState = sessionForm.getFieldState;
      (sessionForm as any).getFieldState = (name: any) =>
        patchFieldState(originalGetFieldState(name), name as string);

      const originalGetFieldSnapshot = sessionForm.getFieldSnapshot;
      (sessionForm as any).getFieldSnapshot = (name: any) =>
        patchFieldState(originalGetFieldSnapshot(name), name as string);

      // APIs that would replace or add values without going through `change()`
      // are not usable inside a session.
      const unsupported = (apiName: string) => () => {
        throw new Error(
          `${apiName}() is not supported on an edit session form.`,
        );
      };
      (sessionForm as any).initialize = unsupported("initialize");
      (sessionForm as any).reset = unsupported("reset");
      (sessionForm as any).restart = unsupported("restart");
      (sessionForm as any).beginEdit = unsupported("beginEdit");
      (sessionForm as any).submit = unsupported("submit");

      const getSessionValues = () => sessionForm.getState().values;

      // Field validators registered on the main form are reused for commit
      // validation, so callers never need to duplicate rules.
      const collectFieldValidators = () => {
        const result: {
          name: string;
          validator: (value: any, allValues: object, meta?: FieldState) => any;
        }[] = [];
        Object.keys(state.fields).forEach((name) => {
          getValidators(state.fields[name]).forEach((validator) => {
            result.push({ name, validator });
          });
        });
        return result;
      };

      const validateCandidate = async (
        candidate: FormValues,
      ): Promise<ValidationErrors> => {
        let formErrors: AnyObject = {};
        if (validate) {
          const result = validate({ ...(candidate as object) } as FormValues);
          const resolved = isPromise(result) ? await result : result;
          if (resolved && typeof resolved === "object") {
            formErrors = { ...(resolved as AnyObject) };
          }
        }

        const fieldErrors: Record<string, any> = {};
        const validators = collectFieldValidators();
        await Promise.all(
          validators.map(({ name, validator }) => {
            const field = state.fields[name];
            const meta =
              field && (validator.length === 0 || validator.length === 3)
                ? publishFieldState(
                    {
                      ...state.formState,
                      values: candidate,
                      errors: formErrors,
                    } as InternalFormState<FormValues>,
                    field,
                  )
                : undefined;
            const errorOrPromise = validator(
              getIn(candidate as object, name),
              candidate as object,
              meta,
            );
            return Promise.resolve(errorOrPromise).then((error: any) => {
              if (error !== undefined && !(name in fieldErrors)) {
                fieldErrors[name] = error;
              }
            });
          }),
        );

        let errors = formErrors;
        Object.keys(fieldErrors).forEach((name) => {
          errors = (setIn(errors, name, fieldErrors[name]) || {}) as AnyObject;
        });
        return Object.keys(errors).length ? errors : undefined;
      };

      const activeChangedPaths = () => Array.from(modifiedPaths);

      const findConflicts = (
        mainValues: FormValues,
        changedPaths: string[],
      ): string[] =>
        changedPaths.filter(
          (path) =>
            !Object.is(
              getIn(mainValues as object, path),
              getIn(openValues as object, path),
            ),
        );

      const buildCandidate = (
        mainValues: FormValues,
        changedPaths: string[],
      ): FormValues => {
        const sessionValues = getSessionValues();
        let candidate = { ...(mainValues as object) } as FormValues;
        changedPaths.forEach((path) => {
          candidate = (setIn(
            candidate as object,
            path,
            getIn(sessionValues as object, path),
          ) || {}) as FormValues;
        });
        return candidate;
      };

      const applyCandidate = (
        candidate: FormValues,
        changedPaths: string[],
      ) => {
        // A batch defers notification so form subscribers observe exactly one
        // notification containing the complete new values.
        api.batch(() => {
          changedPaths.forEach((path) => {
            api.change(
              path as keyof FormValues,
              getIn(candidate as object, path),
            );
          });
        });
      };

      const settle = (result: EditCommitResult<FormValues>) => {
        const resolve = pendingResolve;
        if (!resolve) {
          return;
        }
        pendingResolve = undefined;
        resolve(result);
      };

      const runCommit = async () => {
        while (pendingResolve && !closed) {
          const startEditVersion = editVersion;
          const startValuesVersion = valuesVersion;
          const startMainValues = state.formState.values;
          const changedPaths = activeChangedPaths();

          // Compare against the main form's latest values on every attempt.
          const mainValues = state.formState.values;
          const conflicts = findConflicts(mainValues, changedPaths);
          if (conflicts.length) {
            // Nothing is written; the session stays open.
            settle({ status: "conflict", conflicts });
            return;
          }

          const candidate = buildCandidate(mainValues, changedPaths);

          let errors: ValidationErrors;
          try {
            errors = await validateCandidate(candidate);
          } catch (error) {
            if (closed || !pendingResolve) {
              return;
            }
            // A rejected validation must not touch the main form or a future
            // session. The session stays open so the user can retry.
            settle({ status: "invalid", errors: undefined });
            return;
          }

          if (closed || !pendingResolve) {
            return;
          }

          // The user edited again, or the main form's values were replaced,
          // while validation was in flight: the previous result is stale, so
          // recompute conflicts and validate the newest candidate.
          if (
            editVersion !== startEditVersion ||
            valuesVersion !== startValuesVersion ||
            state.formState.values !== startMainValues
          ) {
            continue;
          }

          if (errors && hasAnyError(errors)) {
            settle({ status: "invalid", errors });
            return;
          }

          // One last conflict check against the very latest main values.
          const latestConflicts = findConflicts(
            state.formState.values,
            changedPaths,
          );
          if (latestConflicts.length) {
            settle({ status: "conflict", conflicts: latestConflicts });
            return;
          }

          applyCandidate(
            buildCandidate(state.formState.values, changedPaths),
            changedPaths,
          );
          const committedValues = {
            ...(state.formState.values as object),
          } as FormValues;

          // Success closes the session before resolving.
          closeSession();
          settle({ status: "committed", values: committedValues });
          return;
        }
      };

      const commit = (): Promise<EditCommitResult<FormValues>> => {
        if (closed) {
          // A closed session must never write to the main form.
          return Promise.resolve({ status: "cancelled" });
        }
        if (pendingResolve) {
          throw new Error(
            "A commit is already in progress for this edit session.",
          );
        }
        return new Promise<EditCommitResult<FormValues>>((resolve) => {
          pendingResolve = resolve;
          runCommit().catch(() => {
            settle({ status: "invalid", errors: undefined });
          });
        });
      };

      const cancel = () => {
        const resolve = pendingResolve;
        pendingResolve = undefined;
        closeSession();
        if (resolve) {
          resolve({ status: "cancelled" });
        }
      };

      activeEditSession = { close: cancel, token };

      return {
        form: sessionForm,
        commit,
        cancel,
      };
    },
    blur: (name: keyof FormValues) => {
      const { fields, formState } = state;
      const previous = fields[name as string];
      if (previous) {
        // can only blur registered fields
        delete formState.active;
        fields[name as string] = {
          ...previous,
          active: false,
          touched: true,
        };
        if (validateOnBlur) {
          runValidation(name as string, () => {
            notifyFieldListeners(undefined);
            notifyFormListeners();
          });
        } else {
          notifyFieldListeners(undefined);
          notifyFormListeners();
        }
      }
    },

    change: <F extends keyof FormValues>(name: F, value?: FormValues[F]) => {
      const { fields, formState } = state;
      if (getIn(formState.values as object, name as string) !== value) {
        changeValue(state, name as string, () => value);
        const previous = fields[name as string];
        if (previous) {
          // only track modified for registered fields
          fields[name as string] = {
            ...previous,
            modified: true,
            modifiedSinceLastSubmit: !!formState.lastSubmittedValues,
          };
        }
        if (validateOnBlur) {
          notifyFieldListeners(undefined);
          notifyFormListeners();
        } else {
          runValidation(name as string, () => {
            notifyFieldListeners(undefined);
            notifyFormListeners();
          });
        }
      }
    },

    get destroyOnUnregister() {
      return !!destroyOnUnregister;
    },

    set destroyOnUnregister(value: boolean) {
      destroyOnUnregister = value;
    },

    get ignoreUnregister() {
      return !!ignoreUnregister;
    },

    set ignoreUnregister(value: boolean) {
      ignoreUnregister = value;
    },

    focus: (name: keyof FormValues) => {
      const field = state.fields[name as string];
      if (field && !field.active) {
        state.formState.active = name as string;
        field.active = true;
        field.visited = true;
        notifyFieldListeners(undefined);
        notifyFormListeners();
      }
    },

    mutators: mutatorsApi,

    getFieldState: <F extends keyof FormValues>(name: F) => {
      const field = state.fields[name as string];
      return field && field.lastFieldState;
    },

    getRegisteredFields: () => Object.keys(state.fields),

    getState: () => calculateNextFormState(),

    initialize: (data: AnyObject | ((values: AnyObject) => Object)) => {
      const { fields, formState } = state;
      const safeFields = { ...fields };
      const values = typeof data === "function" ? data(formState.values as object) : data;
      if (!keepDirtyOnReinitialize) {
        formState.values = values as FormValues;
      }
      // save dirty values
      const savedDirtyValues = keepDirtyOnReinitialize
        ? Object.keys(safeFields).reduce((result, key) => {
          const field = safeFields[key];
          const pristine = field.isEqual(
            getIn(formState.values as object, key),
            getIn(formState.initialValues as object || {}, key),
          );
          if (!pristine) {
            // Check if any other registered field is a child of this field
            // e.g., if key is "customers" and "customers[0].firstName" exists, skip "customers"
            const hasChildFields = Object.keys(safeFields).some((otherKey) =>
              otherKey !== key && (otherKey.startsWith(key + '[') || otherKey.startsWith(key + '.'))
            );
            if (!hasChildFields) {
              result[key] = getIn(formState.values as object, key);
            }
          }
          return result;
        }, {} as Record<string, any>)
        : {};
      // update initialValues and values
      formState.initialValues = values as InitialFormValues;
      formState.values = values as FormValues;
      Object.keys(savedDirtyValues).forEach((key) => {
        formState.values =
          ((setIn(formState.values as object, key, savedDirtyValues[key]) as unknown) as FormValues) || ({} as FormValues);
      });
      bumpValuesVersion();
      // Recalculate modified flag for all fields based on new initialValues
      Object.keys(safeFields).forEach((key) => {
        const field = safeFields[key];
        const currentValue = getIn(formState.values as object, key);
        const initialValue = getIn(formState.initialValues as object || {}, key);
        const pristine = field.isEqual(currentValue, initialValue);
        field.modified = !pristine;
      });
      runValidation(undefined, () => {
        notifyFieldListeners(undefined);
        notifyFormListeners();
      });
    },

    isValidationPaused: () => validationPaused,

    pauseValidation: (preventNotification: boolean = true) => {
      validationPaused = true;
      preventNotificationWhileValidationPaused = preventNotification;
    },

    registerField: <F extends keyof FormValues>(
      name: F,
      subscriber: FieldSubscriber<FormValues[F]>,
      subscription: FieldSubscription = {},
      fieldConfig?: FieldConfig<FormValues[F]>,
    ): Unsubscribe => {
      if (!state.fieldSubscribers[name as string]) {
        state.fieldSubscribers[name as string] = { index: 0, entries: {} };
      }
      const index = state.fieldSubscribers[name as string].index++;

      // save field subscriber callback
      state.fieldSubscribers[name as string].entries[index] = {
        subscriber: memoize(subscriber),
        subscription: subscription as Subscription,
        notified: false,
      };

      // create initial field state if not exists
      const field = state.fields[name as string] || {
        active: false,
        afterSubmit: fieldConfig && fieldConfig.afterSubmit,
        beforeSubmit: fieldConfig && fieldConfig.beforeSubmit,
        data: (fieldConfig && fieldConfig.data) || {},
        isEqual: tripleEquals,
        lastFieldState: undefined,
        modified: false,
        modifiedSinceLastSubmit: false,
        name: name as string,
        touched: false,
        valid: true,
        validateFields: fieldConfig && fieldConfig.validateFields,
        validators: {},
        validating: false,
        asyncValidationCount: 0,
        asyncValidationKey: 0,
        instanceId: undefined,
        visited: false,
        blur: () => api.blur(name),
        change: (value) => api.change(name, value),
        focus: () => api.focus(name),
      };
      // Mutators can create a field in order to keep the field states
      // We must update this field when registerField is called afterwards
      if (typeof field.blur !== 'function') field.blur = () => api.blur(name);
      if (typeof field.change !== 'function') field.change = (value) => api.change(name, value);
      if (typeof field.focus !== 'function') field.focus = () => api.focus(name);
      field.isEqual =
        (fieldConfig && fieldConfig.isEqual) ||
        (state.fields[name as string] && state.fields[name as string].isEqual) ||
        tripleEquals;
      // Ensure instanceId and async validation counters exist (for fields created by mutators)
      field.instanceId = field.instanceId ?? ++nextFieldInstanceId;
      field.asyncValidationCount = field.asyncValidationCount ?? 0;
      field.asyncValidationKey = field.asyncValidationKey ?? 0;
      state.fields[name as string] = field;
      let haveValidator = false;
      const silent = fieldConfig && fieldConfig.silent;
      const isAsync = fieldConfig && fieldConfig.async;
      const notify = () => {
        const callback = () => {
          if (silent && state.fields[name as string]) {
            notifyFieldListeners(name as string);
          } else {
            notifyFormListeners();
            notifyFieldListeners(undefined);
          }
        };
        executeCallback(callback, !!isAsync);
      };
      if (fieldConfig) {
        haveValidator = !!(
          fieldConfig.getValidator && fieldConfig.getValidator()
        );
        if (fieldConfig.getValidator) {
          state.fields[name as string].validators[index] = fieldConfig.getValidator;
        }

        const noValueInFormState =
          getIn(state.formState.values as object, name as string) === undefined;
        const currentValue = getIn(state.formState.values as object, name as string);
        const currentInitialValue = getIn(state.formState.initialValues as object, name as string);
        
        if (
          fieldConfig.initialValue !== undefined &&
          (noValueInFormState ||
            currentValue === currentInitialValue)
          // only initialize if we don't yet have any value for this field
        ) {
          state.formState.initialValues = setIn(
            state.formState.initialValues || {},
            name as string,
            fieldConfig.initialValue,
          ) as InitialFormValues;
          state.formState.values = (setIn(
            (state.formState.values as object) || {},
            name as string,
            fieldConfig.initialValue,
          ) || {}) as FormValues;
          bumpValuesVersion();
          runValidation(undefined, notify);
        } else if (
          // Fix #988: Update initialValue when field's initialValue prop changes
          // (e.g., after submit when the "saved" value changes)
          // but don't overwrite user's current value
          fieldConfig.initialValue !== undefined &&
          fieldConfig.initialValue !== currentInitialValue &&
          currentValue !== undefined
        ) {
          state.formState.initialValues = setIn(
            state.formState.initialValues || {},
            name as string,
            fieldConfig.initialValue,
          ) as InitialFormValues;
          // Re-run validation since dirty state may have changed
          runValidation(undefined, notify);
        }

        // only use defaultValue if we don't yet have any value for this field
        if (
          fieldConfig.defaultValue !== undefined &&
          fieldConfig.initialValue === undefined &&
          getIn(state.formState.initialValues as object, name as string) === undefined &&
          noValueInFormState
        ) {
          state.formState.values = (setIn(
            (state.formState.values as object) || {},
            name as string,
            fieldConfig.defaultValue,
          ) || {}) as FormValues;
          bumpValuesVersion();
        }
      }

      if (haveValidator) {
        runValidation(undefined, notify);
      } else {
        notify();
      }

      return () => {
        let validatorRemoved = false;
        // istanbul ignore next
        if (state.fields[name as string] && state.fields[name as string].validators) {
          // state.fields[name] may have been removed by a mutator (e.g., renameField #191)
          validatorRemoved = !!(
            state.fields[name as string].validators[index] &&
            state.fields[name as string].validators[index]()
          );
          delete state.fields[name as string].validators[index];
        }
        let hasFieldSubscribers = !!state.fieldSubscribers[name as string];
        if (hasFieldSubscribers && state.fieldSubscribers[name as string].entries) {
          // state.fieldSubscribers[name] may have been removed by a mutator (e.g., renameField #191)
          delete state.fieldSubscribers[name as string].entries[index];
        }
        let lastOne =
          hasFieldSubscribers &&
          state.fieldSubscribers[name as string] &&
          state.fieldSubscribers[name as string].entries &&
          !Object.keys(state.fieldSubscribers[name as string].entries).length;
        if (lastOne) {
          delete state.fieldSubscribers[name as string];
          delete state.fields[name as string];
          if (validatorRemoved) {
            state.formState.errors =
              setIn(state.formState.errors, name as string, undefined) || {};
          }
          if (destroyOnUnregister && !ignoreUnregister) {
            state.formState.values =
              (setIn(state.formState.values as object, name as string, undefined, true) as FormValues) || ({} as FormValues);
            bumpValuesVersion();
          }
        }
        if (!silent) {
          if (validatorRemoved) {
            runValidation(undefined, () => {
              notifyFormListeners();
              notifyFieldListeners(undefined);
            });
          } else if (lastOne) {
            // values or errors may have changed
            notifyFormListeners();
          }
        }
      };
    },

    reset: (initialValues = state.formState.initialValues) => {
      if (state.formState.submitting) {
        state.formState.resetWhileSubmitting = true;
      }
      state.formState.submitFailed = false;
      state.formState.submitSucceeded = false;
      delete state.formState.submitError;
      delete state.formState.submitErrors;
      delete state.formState.lastSubmittedValues;
      api.initialize((initialValues || {}) as InitialFormValues);
    },

    /**
     * Resets all field flags (e.g. touched, visited, etc.) to their initial state
     */
    resetFieldState: (name: keyof FormValues) => {
      const field = state.fields[name as string];
      state.fields[name as string] = {
        ...field,
        ...{
          active: false,
          lastFieldState: undefined,
          modified: false,
          touched: false,
          valid: true,
          validating: false,
          // Preserve instanceId, asyncValidationCount but bump key to invalidate in-flight validations
          instanceId: field.instanceId ?? ++nextFieldInstanceId,
          asyncValidationCount: field.asyncValidationCount ?? 0,
          asyncValidationKey: (field.asyncValidationKey ?? 0) + 1,
          visited: false,
        },
      };
      runValidation(undefined, () => {
        notifyFieldListeners(undefined);
        notifyFormListeners();
      });
    },

    /**
     * Returns the form to a clean slate; that is:
     * - Clear all values
     * - Resets all fields to their initial state
     */
    restart: (initialValues = state.formState.initialValues) => {
      api.batch(() => {
        for (const name in state.fields) {
          const field = state.fields[name];
          state.fields[name] = {
            ...field,
            ...{
              active: false,
              lastFieldState: undefined,
              modified: false,
              modifiedSinceLastSubmit: false,
              touched: false,
              valid: true,
              validating: false,
              // Preserve instanceId, asyncValidationCount but bump key to invalidate in-flight validations
              instanceId: field.instanceId ?? ++nextFieldInstanceId,
              asyncValidationCount: field.asyncValidationCount ?? 0,
              asyncValidationKey: (field.asyncValidationKey ?? 0) + 1,
              visited: false,
            },
          };
        }
        api.reset((initialValues || {}) as InitialFormValues);
      });
    },

    resumeValidation: () => {
      validationPaused = false;
      preventNotificationWhileValidationPaused = false;
      if (validationBlocked) {
        // validation was attempted while it was paused, so run it now
        runValidation(undefined, () => {
          notifyFieldListeners(undefined);
          notifyFormListeners();
        });
      }
      validationBlocked = false;
    },

    setConfig: <K extends ConfigKey>(
      name: K,
      value: Config<FormValues, InitialFormValues>[K]
    ): void => {
      switch (name) {
        case "debug":
          debug = (typeof value === "function" ? value : undefined) as DebugFunction<FormValues, InitialFormValues>;
          break;
        case "destroyOnUnregister":
          destroyOnUnregister = value as boolean;
          break;
        case "ignoreUnregister":
          ignoreUnregister = value as boolean;
          break;
        case "initialValues":
          api.initialize(value as InitialFormValues);
          break;
        case "keepDirtyOnReinitialize":
          keepDirtyOnReinitialize = value as boolean;
          break;
        case "mutators":
          mutators = value as any;
          if (value) {
            Object.keys(mutatorsApi).forEach((key) => {
              if (!(key in (value as any))) {
                delete mutatorsApi[key];
              }
            });
            Object.keys(value as any).forEach((key) => {
              mutatorsApi[key] = getMutatorApi(key);
            });
          } else {
            Object.keys(mutatorsApi).forEach((key) => {
              delete mutatorsApi[key];
            });
          }
          break;
        case "onSubmit":
          onSubmit = value as any;
          break;
        case "validate":
          validate = value as any;
          runValidation(undefined, () => {
            notifyFieldListeners(undefined);
            notifyFormListeners();
          });
          break;
        case "validateOnBlur":
          validateOnBlur = value as boolean;
          break;
        case "callbackScheduler":
          callbackScheduler = value as ((callback: () => void) => void) | undefined;
          break;
        default:
          throw new Error("Unrecognised option " + name);
      }
    },

    setCallbackScheduler: (scheduler?: (callback: () => void) => void) => {
      callbackScheduler = scheduler;
    },

    submit: (): Promise<FormValues | undefined> => {
      const { formState } = state;

      if (formState.submitting) {
        return Promise.resolve(undefined);
      }

      formState.lastSubmittedValues = { ...formState.values };

      // Call beforeSubmit first to allow fields to format values (e.g., formatOnBlur)
      // before validation runs. This ensures that when submitting via Enter key,
      // the formatOnBlur logic runs before checking for sync errors.
      const submitIsBlocked = beforeSubmit();
      if (submitIsBlocked) {
        return Promise.resolve(undefined);
      }

      if (hasSyncErrors()) {
        markAllFieldsTouched();
        resetModifiedAfterSubmit();
        state.formState.submitFailed = true;
        notifyFormListeners();
        notifyFieldListeners(undefined);
        return Promise.resolve(undefined);
      }

      // Only clear submit errors if we're actually proceeding with submission
      delete formState.submitErrors;
      delete formState.submitError;
      const asyncValidationPromisesKeys = Object.keys(asyncValidationPromises);
      if (asyncValidationPromisesKeys.length) {
        // still waiting on async validation to complete...
        return Promise.all(
          asyncValidationPromisesKeys.map(
            (key) => asyncValidationPromises[Number(key)],
          ),
        ).then(
          () => api.submit(),
          (err) => {
            console.error(err);
            return undefined;
          }
        ) as Promise<FormValues | undefined>;
      }

      let resolvePromise: any
      let completeCalled = false;
      const complete = (errors: AnyObject | undefined) => {
        formState.submitting = false;
        const { resetWhileSubmitting } = formState;
        if (resetWhileSubmitting) {
          formState.resetWhileSubmitting = false;
        }
        if (errors && hasAnyError(errors)) {
          formState.submitFailed = true;
          formState.submitSucceeded = false;
          formState.submitErrors = errors;
          formState.submitError = errors[FORM_ERROR];
          markAllFieldsTouched();
        } else {
          if (!resetWhileSubmitting) {
            formState.submitFailed = false;
            formState.submitSucceeded = true;
          }
          afterSubmit();
        }
        notifyFormListeners();
        notifyFieldListeners(undefined);
        completeCalled = true;
        if (resolvePromise) {
          resolvePromise(errors);
        }
        return errors;
      };

      formState.submitting = true;
      formState.submitFailed = false;
      formState.submitSucceeded = false;
      formState.lastSubmittedValues = { ...formState.values };
      resetModifiedAfterSubmit();

      // onSubmit is either sync, callback or async with a Promise
      const result = onSubmit(formState.values, api, complete);

      if (!completeCalled) {
        if (result && isPromise(result)) {
          // onSubmit is async with a Promise
          notifyFormListeners(); // let everyone know we are submitting
          notifyFieldListeners(undefined); // notify fields also
          return (result as Promise<FormValues | undefined>).then(
            (value) => {
              complete(value as AnyObject);
              return value;
            },
            (error) => {
              complete(undefined);
              throw error;
            }
          );
        } else if (onSubmit.length >= 3) {
          // must be async, so we should return a Promise
          notifyFormListeners(); // let everyone know we are submitting
          notifyFieldListeners(undefined); // notify fields also
          return new Promise<FormValues | undefined>((resolve) => {
            resolvePromise = resolve;
          });
        } else {
          // onSubmit is sync
          complete(result as FormValues);
        }
      }
      return Promise.resolve(undefined as FormValues | undefined);
    },

    subscribe: (
      subscriber: FormSubscriber<FormValues, InitialFormValues>,
      subscription: FormSubscription,
    ): Unsubscribe => {
      if (!subscriber) {
        throw new Error("No callback given.");
      }
      if (!subscription) {
        throw new Error(
          "No subscription provided. What values do you want to listen to?",
        );
      }
      const memoized = memoize(subscriber);
      const { subscribers } = state;
      const index = subscribers.index++;
      subscribers.entries[index] = {
        subscriber: memoized as Subscriber<FormState<FormValues, InitialFormValues>>,
        subscription: subscription as Subscription,
        notified: false,
      };
      const nextFormState = calculateNextFormState();
      notifySubscriber(
        memoized as Subscriber<FormState<FormValues, InitialFormValues>>,
        subscription as Subscription,
        nextFormState,
        nextFormState,
        filterFormState,
        true,
      );
      return () => {
        delete subscribers.entries[index];
      };
    },

    // useSyncExternalStore compatible APIs
    subscribeFieldState: <F extends keyof FormValues>(
      name: F,
      onChange: () => void,
      subscription: FieldSubscription
    ): Unsubscribe => {
      // Subscribe to field changes using the existing registerField mechanism
      return api.registerField(
        name,
        onChange,
        subscription
      );
    },

    getFieldSnapshot: <F extends keyof FormValues>(
      name: F
    ): FieldState<FormValues[F]> | undefined => {
      const field = state.fields[name as string];
      if (!field) {
        return undefined;
      }
      return publishFieldState(state.formState, field);
    },

    subscribeFormState: (
      onChange: () => void,
      subscription: FormSubscription
    ): Unsubscribe => {
      // Subscribe to form changes using the existing subscribe mechanism
      return api.subscribe(
        onChange,
        subscription
      );
    },

    getFormSnapshot: (): FormState<FormValues, InitialFormValues> => {
      return calculateNextFormState();
    },
  };
  return api;
}

export default createForm;
