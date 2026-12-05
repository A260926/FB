export type Subscription = { [key: string]: boolean | undefined };
export type Subscriber<V> = (value: V) => void;
export type IsEqual = (a: any, b: any) => boolean;

export interface AnyObject {
  [key: string]: any;
}

export type ValidationErrors = AnyObject | undefined;
export type SubmissionErrors = AnyObject | undefined;

export interface FormSubscription extends Subscription {
  active?: boolean;
  dirty?: boolean;
  dirtyFields?: boolean;
  dirtyFieldsSinceLastSubmit?: boolean;
  dirtySinceLastSubmit?: boolean;
  modifiedSinceLastSubmit?: boolean;
  error?: boolean;
  errors?: boolean;
  hasSubmitErrors?: boolean;
  hasValidationErrors?: boolean;
  initialValues?: boolean;
  invalid?: boolean;
  modified?: boolean;
  pristine?: boolean;
  submitError?: boolean;
  submitErrors?: boolean;
  submitFailed?: boolean;
  submitting?: boolean;
  submitSucceeded?: boolean;
  touched?: boolean;
  valid?: boolean;
  validating?: boolean;
  values?: boolean;
  visited?: boolean;
}

export interface FormState<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> {
  active?: undefined | keyof FormValues;
  dirty?: boolean;
  dirtyFields?: { [key: string]: boolean };
  dirtyFieldsSinceLastSubmit?: { [key: string]: boolean };
  dirtySinceLastSubmit?: boolean;
  error?: any;
  errors?: ValidationErrors;
  hasSubmitErrors?: boolean;
  hasValidationErrors?: boolean;
  initialValues?: InitialFormValues;
  invalid?: boolean;
  modified?: { [key: string]: boolean };
  modifiedSinceLastSubmit?: boolean;
  pristine?: boolean;
  submitError?: any;
  submitErrors?: SubmissionErrors;
  submitFailed?: boolean;
  submitSucceeded?: boolean;
  submitting?: boolean;
  touched?: { [key: string]: boolean };
  valid?: boolean;
  validating?: boolean;
  values: FormValues;
  visited?: { [key: string]: boolean };
}

export type FormSubscriber<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> = Subscriber<FormState<FormValues, InitialFormValues>>;

export interface FieldState<FieldValue = any> {
  active?: boolean;
  blur: () => void;
  change: (value: FieldValue | undefined) => void;
  data?: AnyObject;
  dirty?: boolean;
  dirtySinceLastSubmit?: boolean;
  error?: any;
  focus: () => void;
  initial?: FieldValue;
  invalid?: boolean;
  length?: number;
  modified?: boolean;
  modifiedSinceLastSubmit?: boolean;
  name: string;
  pristine?: boolean;
  submitError?: any;
  submitFailed?: boolean;
  submitSucceeded?: boolean;
  submitting?: boolean;
  touched?: boolean;
  valid?: boolean;
  validating?: boolean;
  value?: FieldValue;
  visited?: boolean;
}

export interface FieldSubscription {
  active?: boolean;
  data?: boolean;
  dirty?: boolean;
  dirtySinceLastSubmit?: boolean;
  error?: boolean;
  initial?: boolean;
  invalid?: boolean;
  length?: boolean;
  modified?: boolean;
  modifiedSinceLastSubmit?: boolean;
  pristine?: boolean;
  submitError?: boolean;
  submitFailed?: boolean;
  submitSucceeded?: boolean;
  submitting?: boolean;
  touched?: boolean;
  valid?: boolean;
  validating?: boolean;
  value?: boolean;
  visited?: boolean;
}

export type FieldSubscriber<FieldValue = any> = Subscriber<FieldState<FieldValue>>;

export type Subscribers<T extends Object> = {
  index: number;
  entries: {
    [key: number]: {
      subscriber: Subscriber<T>;
      subscription: Subscription;
      notified: boolean;
    };
  };
};

export type Unsubscribe = () => void;

export type FieldValidator<FieldValue = any> = (
  value: FieldValue,
  allValues: object,
  meta?: FieldState<FieldValue>
) => any | Promise<any>;

export type GetFieldValidator<FieldValue = any> = () => FieldValidator<FieldValue> | undefined;

export interface FieldConfig<FieldValue = any> {
  afterSubmit?: () => void;
  beforeSubmit?: () => void | false;
  data?: any;
  defaultValue?: any;
  getValidator?: GetFieldValidator<FieldValue>;
  initialValue?: any;
  isEqual?: IsEqual;
  silent?: boolean;
  validateFields?: string[];
  async?: boolean;
}

export type RegisterField<FormValues = Record<string, any>> = <F extends keyof FormValues>(
  name: F,
  subscriber: FieldSubscriber<FormValues[F]>,
  subscription: FieldSubscription,
  config?: FieldConfig<FormValues[F]>
) => Unsubscribe;

/**
 * Possible outcomes of an edit session {@link EditSession.commit}.
 *
 * - `committed`: the edited paths were merged into the main form and the session is closed.
 * - `invalid`: the candidate values failed the main form's validation; nothing was written
 *   and the session stays open so the user can keep editing.
 * - `conflict`: at least one actually edited path changed on the main form after the session
 *   opened; nothing was written and the session stays open.
 * - `cancelled`: the session was cancelled (or closed) before the commit could finish,
 *   including validation results that arrived too late.
 */
export type EditSessionCommitStatus =
  | "committed"
  | "invalid"
  | "conflict"
  | "cancelled";

export interface EditSessionCommitResult<FormValues = Record<string, any>> {
  status: EditSessionCommitStatus;
  /**
   * Validation errors of the latest candidate values. Present (and possibly empty)
   * when `status` is `invalid`.
   */
  errors?: ValidationErrors;
  /**
   * Edited paths whose value on the main form no longer matches the value captured
   * when the session opened. Present when `status` is `conflict`.
   */
  conflicts?: string[];
  /**
   * The main form's values after a successful commit. Present when `status`
   * is `committed`.
   */
  values?: FormValues;
}

/**
 * An isolated, tentative editing session created by {@link FormApi.beginEdit}.
 *
 * `form` is a fully functional {@link FormApi} seeded with the main form's values
 * at open time. Only the paths passed to `beginEdit` can be modified; all other
 * values remain readable for cross-field validation but are never written back.
 * Nothing reaches the main form until `commit()` succeeds.
 */
export interface EditSession<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> {
  /**
   * The scratch form backing the session. Supports the same field binding,
   * subscription and validation APIs as the main form.
   */
  form: FormApi<FormValues, InitialFormValues>;
  /**
   * Validates the latest candidate values against the main form's record-level
   * and registered field-level rules and merges the actually edited paths into
   * the main form when there are no validation errors or conflicts.
   *
   * Always resolves (never rejects) with an {@link EditSessionCommitResult}.
   * After `invalid` or `conflict` the session remains usable; after `committed`
   * or `cancelled` the session is closed.
   */
  commit: () => Promise<EditSessionCommitResult<FormValues>>;
  /**
   * Discards all tentative edits and closes the session immediately. Any commit
   * still in flight resolves as `cancelled`, even if its validation finishes
   * afterwards.
   */
  cancel: () => void;
}

export interface InternalFieldState<FieldValue = any> {
  active: boolean;
  afterSubmit?: () => void;
  asyncValidationCount: number;
  asyncValidationKey: number;
  beforeSubmit?: () => void | false;
  blur: () => void;
  change: (value: any) => void;
  data: AnyObject;
  focus: () => void;
  instanceId?: number;
  isEqual: IsEqual;
  lastFieldState?: FieldState<FieldValue>;
  length?: any;
  modified: boolean;
  modifiedSinceLastSubmit: boolean;
  name: string;
  touched: boolean;
  validateFields?: string[];
  validators: {
    [index: number]: GetFieldValidator<FieldValue>;
  };
  valid: boolean;
  validating: boolean;
  visited: boolean;
}

export interface InternalFormState<FormValues = Record<string, any>> {
  active?: string;
  asyncErrors: AnyObject;
  dirtySinceLastSubmit: boolean;
  modifiedSinceLastSubmit: boolean;
  error?: any;
  errors: ValidationErrors;
  initialValues?: AnyObject;
  lastSubmittedValues?: AnyObject;
  pristine: boolean;
  resetWhileSubmitting: boolean;
  submitError?: any;
  submitErrors?: AnyObject;
  submitFailed: boolean;
  submitSucceeded: boolean;
  submitting: boolean;
  valid: boolean;
  validating: number;
  values: FormValues;
}

export type ConfigKey =
  | "debug"
  | "destroyOnUnregister"
  | "initialValues"
  | "keepDirtyOnReinitialize"
  | "mutators"
  | "onSubmit"
  | "validate"
  | "validateOnBlur"
  | "callbackScheduler"
  | "ignoreUnregister";

export interface FormApi<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> {
  batch: (fn: () => void) => void;
  blur: (name: keyof FormValues) => void;
  change: <F extends keyof FormValues>(name: F, value?: FormValues[F]) => void;
  destroyOnUnregister: boolean;
  focus: (name: keyof FormValues) => void;
  initialize: (
    data: InitialFormValues | ((values: FormValues) => InitialFormValues)
  ) => void;
  isValidationPaused: () => boolean;
  getFieldState: <F extends keyof FormValues>(
    field: F
  ) => FieldState<FormValues[F]> | undefined;
  getRegisteredFields: () => string[];
  getState: () => FormState<FormValues, InitialFormValues>;
  mutators: Record<string, (...args: any[]) => any>;
  pauseValidation: () => void;
  registerField: RegisterField<FormValues>;
  reset: (initialValues?: InitialFormValues) => void;
  resetFieldState: (name: keyof FormValues) => void;
  restart: (initialValues?: InitialFormValues) => void;
  resumeValidation: () => void;
  setConfig: <K extends ConfigKey>(
    name: K,
    value: Config<FormValues, InitialFormValues>[K]
  ) => void;
  setCallbackScheduler: (scheduler?: (callback: () => void) => void) => void;
  submit: () => Promise<FormValues | undefined> | undefined;
  subscribe: (
    subscriber: FormSubscriber<FormValues, InitialFormValues>,
    subscription: FormSubscription
  ) => Unsubscribe;
  /**
   * Subscribes to the state of a specific field in the form.
   * @param name - The name of the field to subscribe to.
   * @param onChange - A callback function that is called whenever the field state changes.
   * @param subscription - An object specifying which parts of the field state to subscribe to.
   * @returns A function to unsubscribe from the field state updates.
   */
  subscribeFieldState: <F extends keyof FormValues>(
    name: F,
    onChange: () => void,
    subscription: FieldSubscription
  ) => Unsubscribe;

  /**
   * Retrieves a snapshot of the current state of a specific field.
   * @param name - The name of the field to retrieve the state for.
   * @returns The current state of the field, or undefined if the field is not registered.
   */
  getFieldSnapshot: <F extends keyof FormValues>(
    name: F
  ) => FieldState<FormValues[F]> | undefined;

  /**
   * Subscribes to the state of the entire form.
   * @param onChange - A callback function that is called whenever the form state changes.
   * @param subscription - An object specifying which parts of the form state to subscribe to.
   * @returns A function to unsubscribe from the form state updates.
   */
  subscribeFormState: (
    onChange: () => void,
    subscription: FormSubscription
  ) => Unsubscribe;
  /**
   * Retrieves a snapshot of the current state of the form.
   * @returns The current state of the form, represented by `FormState<FormValues, InitialFormValues>`.
   */
  getFormSnapshot: () => FormState<FormValues, InitialFormValues>;
  /**
   * Opens a tentative editing session for the given field paths.
   *
   * The returned {@link EditSession} exposes its own {@link FormApi}, seeded with
   * the main form's current values, that can be edited and validated without the
   * main form observing anything. Only `names` are editable; the other values are
   * available read-only so that cross-field validation keeps working. Calling
   * `commit()` validates the merged candidate values with the main form's own
   * rules and writes the changed paths back atomically.
   *
   * `names` must be mutually distinct paths where no path contains another.
   * Only one active session is supported per form and sessions cannot be nested.
   * @param names - The field paths the session is allowed to modify.
   */
  beginEdit: (names: Array<keyof FormValues | string>) => EditSession<FormValues, InitialFormValues>;
  ignoreUnregister: boolean;
}

export type DebugFunction<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> = (
  state: FormState<FormValues, InitialFormValues>,
  fieldStates: { [key: string]: FieldState<any> }
) => void;

export interface MutableState<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> {
  fieldSubscribers: { [key: string]: Subscribers<FieldState<any>> };
  fields: {
    [key: string]: InternalFieldState<any>;
  };
  formState: InternalFormState<FormValues>;
  lastFormState?: FormState<FormValues, InitialFormValues>;
}

export type GetIn = (state: object, complexKey: string) => any;
export type SetIn = (state: object, key: string, value: any, destroyArrays?: boolean) => object;

export type ChangeValue<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> = (
  state: MutableState<FormValues, InitialFormValues>,
  name: string,
  mutate: (value: any) => any
) => void;

export type RenameField<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> = (
  state: MutableState<FormValues, InitialFormValues>,
  from: string,
  to: string
) => void;

export interface Tools<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> {
  changeValue: ChangeValue<FormValues, InitialFormValues>;
  getIn: GetIn;
  renameField: RenameField<FormValues, InitialFormValues>;
  resetFieldState: (name: string) => void;
  setIn: SetIn;
  shallowEqual: IsEqual;
}

export type Mutator<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> = (
  args: any[],
  state: MutableState<FormValues, InitialFormValues>,
  tools: Tools<FormValues, InitialFormValues>
) => any;

export interface Config<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> {
  debug?: DebugFunction<FormValues, InitialFormValues>;
  destroyOnUnregister?: boolean;
  initialValues?: InitialFormValues;
  keepDirtyOnReinitialize?: boolean;
  mutators?: { [key: string]: Mutator<FormValues, InitialFormValues> };
  onSubmit: (
    values: FormValues,
    form: FormApi<FormValues, InitialFormValues>,
    callback?: (errors?: SubmissionErrors) => void
  ) => SubmissionErrors | Promise<SubmissionErrors> | void;
  validate?: (
    values: FormValues
  ) => ValidationErrors | Promise<ValidationErrors>;
  validateOnBlur?: boolean;
  callbackScheduler?: (callback: () => void) => void;
  ignoreUnregister?: boolean;
}

export type Decorator<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>
> = (form: FormApi<FormValues, InitialFormValues>) => Unsubscribe;

export type StateFilter<T> = (
  state: T,
  previousState: T | undefined,
  subscription: Subscription,
  force: boolean
) => T | undefined; 