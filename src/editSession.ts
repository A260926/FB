import createForm from "./FinalForm";
import getIn from "./structure/getIn";
import setIn from "./structure/setIn";
import toPath from "./structure/toPath";
import isPromise from "./isPromise";
import publishFieldState from "./publishFieldState";
import { ARRAY_ERROR, FORM_ERROR } from "./constants";
import type {
  AnyObject,
  Config,
  EditSession,
  EditSessionCommitResult,
  FieldValidator,
  InternalFieldState,
  InternalFormState,
  ValidationErrors,
} from "./types";

type FormValues = Record<string, any>;
type InitialFormValues = Partial<FormValues>;

/**
 * Bridge the isolated session uses to read the main form and, only after a
 * successful commit, to write the edited paths back. Every method is a closure
 * over the main form's internals, so the session never reaches into them
 * directly.
 */
export interface EditSessionHost<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>,
> {
  getValues: () => FormValues;
  getInitialValues: () => InitialFormValues | undefined;
  getValidate: () => Config<FormValues, InitialFormValues>["validate"];
  getRegisteredFieldNames: () => string[];
  getRegisteredField: (name: string) => InternalFieldState | undefined;
  /** Applies the changed paths to the main form in a single notification. */
  applyChanges: (changes: { path: string; value: any }[]) => void;
  /** Called once, when the session closes (commit success or cancel). */
  onClose: () => void;
}

const hasAnyError = (errors: AnyObject): boolean =>
  Object.keys(errors).some((key) => {
    const value = errors[key];
    if (value && typeof value === "object" && !(value instanceof Error)) {
      return hasAnyError(value);
    }
    return typeof value !== "undefined";
  });

const isPathPrefix = (prefix: string[], path: string[]): boolean =>
  prefix.length <= path.length &&
  prefix.every((segment, index) => segment === path[index]);

const settle = (value: any): Promise<any> =>
  isPromise(value)
    ? Promise.resolve(value).then(
        (resolved) => resolved,
        (error) => error,
      )
    : Promise.resolve(value);

interface CandidateValidationOutcome {
  errors: AnyObject;
  hasErrors: boolean;
}

/**
 * Runs the main form's own record-level and registered field-level validation
 * rules against a tentative candidate value set. The main form's state is never
 * mutated.
 */
const validateCandidate = async <
  FormValues extends Record<string, any>,
  InitialFormValues extends Partial<FormValues>,
>(
  candidate: FormValues,
  host: EditSessionHost<FormValues, InitialFormValues>,
): Promise<CandidateValidationOutcome> => {
  const recordValidate = host.getValidate();
  const recordResult = recordValidate
    ? recordValidate({ ...candidate })
    : undefined;
  let recordErrors: AnyObject;
  try {
    recordErrors = (await settle(recordResult)) || {};
  } catch (error) {
    // Validators are expected to resolve; surface a rejection as a form error
    // rather than letting it escape the commit promise.
    recordErrors = { [FORM_ERROR]: error };
  }

  // publishFieldState only reads values/initialValues for the pieces field
  // validators receive as their third argument.
  const metaFormState = {
    values: candidate,
    initialValues: host.getInitialValues(),
  } as unknown as InternalFormState<FormValues>;

  let merged: AnyObject = { ...recordErrors };

  await Promise.all(
    host.getRegisteredFieldNames().map(async (name) => {
      const field = host.getRegisteredField(name);
      if (!field || !field.validators) {
        return;
      }
      const validators = Object.keys(field.validators)
        .map((index) => field.validators[Number(index)]())
        .filter(
          (validator): validator is FieldValidator =>
            typeof validator === "function",
        );
      if (!validators.length) {
        return;
      }

      const value = getIn(candidate as object, name);
      const meta = publishFieldState(metaFormState, field);
      // This validation runs outside the scratch form's lifecycle, so the meta
      // handed to arity-3 validators must not be able to mutate the main form.
      // Validators read meta; any change/blur/focus call is made a no-op.
      meta.change = () => {};
      meta.blur = () => {};
      meta.focus = () => {};
      const resolved = await Promise.all(
        validators.map((validator) => {
          try {
            return settle(
              validator(
                value,
                candidate as object,
                validator.length === 0 || validator.length === 3
                  ? meta
                  : undefined,
              ),
            );
          } catch (error) {
            return Promise.resolve(error);
          }
        }),
      );

      // first registered validator wins, mirroring final-form field validation
      const error = resolved.find(
        (candidateError) => candidateError !== undefined,
      );
      if (error && error[ARRAY_ERROR]) {
        const existing = getIn(merged, name);
        const copy: any = Array.isArray(existing) ? [...existing] : [];
        copy[ARRAY_ERROR] = error[ARRAY_ERROR];
        merged = setIn(merged, name, copy) || {};
      } else {
        // setIn(..., undefined) also clears a record-level error at this path,
        // matching final-form's field-level precedence.
        merged = setIn(merged, name, error) || {};
      }
    }),
  );

  return { errors: merged, hasErrors: hasAnyError(merged) };
};

export interface CreateEditSessionOptions<
  FormValues = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>,
> {
  names: string[];
  host: EditSessionHost<FormValues, InitialFormValues>;
}

/**
 * Creates an isolated editing session backed by a real final-form instance so
 * that field bindings, subscriptions and validation keep working, while the
 * main form observes nothing until {@link EditSession.commit} succeeds.
 */
const createEditSession = <
  FormValues extends Record<string, any> = Record<string, any>,
  InitialFormValues extends Partial<FormValues> = Partial<FormValues>,
>(
  options: CreateEditSessionOptions<FormValues, InitialFormValues>,
): EditSession<FormValues, InitialFormValues> => {
  const { names, host } = options;
  const editablePaths = names.map((name) => toPath(name));

  // Reject overlapping paths up front: an editable path must neither contain
  // nor be contained by another one.
  editablePaths.forEach((path, index) => {
    editablePaths.forEach((other, otherIndex) => {
      if (
        index !== otherIndex &&
        (isPathPrefix(path, other) || isPathPrefix(other, path))
      ) {
        throw new Error(
          `beginEdit() paths must not contain one another: "${names[index]}" overlaps "${names[otherIndex]}"`,
        );
      }
    });
  });

  const isEditable = (name: string): boolean => {
    const path = toPath(name);
    return editablePaths.some(
      (editable) =>
        isPathPrefix(editable, path) || isPathPrefix(path, editable),
    );
  };

  const guardEditable = (name: string): void => {
    if (!isEditable(name)) {
      throw new Error(
        `Edit session may only change the paths passed to beginEdit(); "${name}" is not editable`,
      );
    }
  };

  // Values captured when the session opens. Like final-form itself, only the
  // root is copied: nested references are shared until a path is reassigned
  // through the guarded change API, which is exactly what Object.is conflict
  // detection relies on.
  const openValues = { ...host.getValues() } as FormValues;
  const baseline: { [path: string]: any } = {};
  names.forEach((name) => {
    baseline[name] = getIn(openValues as object, name);
  });

  // The scratch form is seeded with the main form's current values. Its
  // onSubmit is a no-op: saving goes through commit(), and the main form's
  // onSubmit must never see tentative values. Record-level validation is
  // delegated to the main form's current rule so live validation on the
  // scratch form works without the caller copying anything; reading through
  // host.getValidate() also picks up setConfig() changes.
  const form = createForm<FormValues, InitialFormValues>({
    initialValues: { ...openValues } as unknown as InitialFormValues,
    onSubmit: () => {},
    validate: (values) => {
      const recordValidate = host.getValidate();
      return recordValidate
        ? recordValidate(values)
        : (undefined as ValidationErrors);
    },
  });

  // Reuse the main form's already-registered field validators without asking
  // the caller to copy any rules: mirror each main-form field (its validator
  // slots, equality and validation dependencies) onto the scratch form so live
  // field-level validation, field state and subscriptions all keep working.
  host.getRegisteredFieldNames().forEach((name) => {
    const mainField = host.getRegisteredField(name) as InternalFieldState;
    const config = {
      isEqual: mainField.isEqual,
      validateFields: mainField.validateFields,
      data: mainField.data,
    };
    if (Object.keys(mainField.validators).length) {
      // One scratch validator slot per main-form slot preserves ordering and
      // the "first registered validator wins" rule.
      Object.keys(mainField.validators).forEach((index) => {
        form.registerField(
          name as any,
          () => {},
          {},
          { ...config, getValidator: mainField.validators[Number(index)] },
        );
      });
    } else {
      // Make sure the field (and its isEqual/data configuration) exists on the
      // scratch form even when it has no validator.
      form.registerField(name as any, () => {}, {}, config);
    }
  });

  // Lock every mutating entry point to the editable paths.
  const originalChange = form.change;
  form.change = ((name: any, value?: any) => {
    guardEditable(name as string);
    originalChange(name, value);
  }) as typeof form.change;

  const originalBlur = form.blur;
  form.blur = ((name: any) => {
    guardEditable(name as string);
    originalBlur(name);
  }) as typeof form.blur;

  const originalFocus = form.focus;
  form.focus = ((name: any) => {
    guardEditable(name as string);
    originalFocus(name);
  }) as typeof form.focus;

  const originalRegisterField = form.registerField;
  form.registerField = ((name: any, ...args: any[]) => {
    guardEditable(name as string);
    return originalRegisterField(name, ...(args as [any, any, any?]));
  }) as typeof form.registerField;

  form.initialize = (() => {
    // initialize() replaces every value, which would let non-editable paths be
    // modified, so it is not available inside an edit session.
    throw new Error("initialize() is not available inside an edit session");
  }) as typeof form.initialize;

  form.reset = (() => {
    // Restore every editable path to the value captured when the session
    // opened. Non-editable paths never changed, so they need no work.
    form.batch(() => {
      names.forEach((name) => {
        originalChange(name as any, baseline[name]);
      });
    });
  }) as typeof form.reset;

  let closed = false;
  let inFlight: Promise<EditSessionCommitResult<FormValues>> | undefined;

  const editedPaths = (): string[] =>
    names.filter(
      (name) =>
        !Object.is(
          getIn(form.getState().values as object, name),
          baseline[name],
        ),
    );

  const buildCandidate = (changed: string[]): FormValues => {
    // Start from the main form's latest values (preserving external changes to
    // non-edited paths), then overlay every path the scratch form actually
    // changed relative to the open-time baseline. setIn copies each node along
    // the edited paths, leaving every other reference untouched.
    let candidate = { ...host.getValues() } as object;
    const scratchValues = form.getState().values;
    changed.forEach((name) => {
      candidate = setIn(candidate, name, getIn(scratchValues as object, name));
    });
    return candidate as FormValues;
  };

  const findConflicts = (changed: string[]): string[] => {
    const currentMainValues = host.getValues();
    return changed.filter((name) => {
      const current = getIn(currentMainValues as object, name);
      return !Object.is(current, baseline[name]);
    });
  };

  const close = (): void => {
    if (closed) {
      return;
    }
    closed = true;
    host.onClose();
  };

  const cancel = (): void => {
    // Idempotent and immediate. Any in-flight commit observes `closed` as soon
    // as its current validation settles and resolves as cancelled; its late
    // results can never reach the main form.
    close();
  };

  const runCommit = async (): Promise<EditSessionCommitResult<FormValues>> => {
    // Each loop round judges the newest candidate against the newest main
    // values. Whenever either side changes while validation is awaited, the
    // stale result is discarded and the round restarts.
    while (!closed) {
      const changed = editedPaths();
      if (!changed.length) {
        // Nothing actually edited: succeed without writing anything.
        close();
        return { status: "committed", values: host.getValues() };
      }

      const conflicts = findConflicts(changed);
      if (conflicts.length) {
        return { status: "conflict", conflicts };
      }

      // final-form replaces the values reference on every mutation, so
      // reference identity tells us whether the inputs changed while we wait.
      const mainValuesRef = host.getValues();
      const scratchValuesRef = form.getState().values;

      const candidate = buildCandidate(changed);
      const outcome = await validateCandidate(candidate, host);

      if (closed) {
        return { status: "cancelled" };
      }
      if (
        host.getValues() !== mainValuesRef ||
        form.getState().values !== scratchValuesRef
      ) {
        // Stale validation: scratch edits or main-form changes landed while
        // waiting. Re-check conflicts and re-validate from scratch.
        continue;
      }

      if (outcome.hasErrors) {
        return {
          status: "invalid",
          errors: outcome.errors as ValidationErrors,
        };
      }

      // Re-check conflicts immediately before writing; the reference check
      // above makes this a no-op in practice but keeps the guarantee explicit.
      const finalConflicts = findConflicts(changed);
      if (finalConflicts.length) {
        return { status: "conflict", conflicts: finalConflicts };
      }

      // Atomic write of every actually changed path through the host. A
      // conflict above returns before any write, so there are never partial
      // saves.
      const scratchValues = form.getState().values;
      host.applyChanges(
        changed.map((name) => ({
          path: name,
          value: getIn(scratchValues as object, name),
        })),
      );
      close();
      return { status: "committed", values: host.getValues() };
    }
    return { status: "cancelled" };
  };

  const commit = (): Promise<EditSessionCommitResult<FormValues>> => {
    if (closed) {
      return Promise.resolve({ status: "cancelled" });
    }
    if (!inFlight) {
      const run = runCommit();
      inFlight = run;
      // Clear only after the assignment above has taken effect. Clearing inside
      // runCommit itself would run synchronously on the no-await paths (during
      // the RHS evaluation) and be clobbered by the assignment, stranding a
      // stale promise that every later commit() would wrongly reuse. The
      // reference guard avoids clearing a newer run.
      run.then(
        () => {
          if (inFlight === run) {
            inFlight = undefined;
          }
        },
        () => {
          if (inFlight === run) {
            inFlight = undefined;
          }
        },
      );
    }
    return inFlight;
  };

  return { form, commit, cancel };
};

export default createEditSession;
