import createForm from "./FinalForm";
import type { EditSessionCommitResult } from "./types";

const onSubmitMock = () => {};

interface Deferred<T> {
  promise: Promise<T>;
  resolve: (value: T) => void;
  reject: (reason?: any) => void;
}

const createDeferred = <T>(): Deferred<T> => {
  let resolve!: (value: T) => void;
  let reject!: (reason?: any) => void;
  const promise = new Promise<T>((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
};

// Lets all already-scheduled promise continuations run.
const flushMicrotasks = (): Promise<void> =>
  new Promise((resolve) => setTimeout(resolve, 0));

// Every invocation of the returned jest.fn gets its own controllable deferred,
// so construction-time, live scratch and commit-time validations can be settled
// independently.
const createAsyncFn = () => {
  const deferreds: Deferred<any>[] = [];
  const fn = jest.fn(() => {
    const deferred = createDeferred<any>();
    deferreds.push(deferred);
    return deferred.promise;
  });
  return { fn, deferreds };
};

// Settles every validation triggered while the form/session was being set up.
const settleSetup = async (
  deferreds: Deferred<any>[],
  value: any = undefined,
) => {
  deferreds.forEach((deferred) => deferred.resolve(value));
  await flushMicrotasks();
};

describe("FinalForm.edit-session", () => {
  describe("isolation", () => {
    it("keeps tentative edits out of the main form's values, field state, subscribers and onSubmit", () => {
      const onSubmit = jest.fn(onSubmitMock);
      const form = createForm({
        initialValues: {
          name: "Alice",
          city: "Paris",
          nested: { zip: "75000" },
        },
        onSubmit,
      });
      const formListener = jest.fn();
      form.subscribe(formListener, { values: true });
      const cityListener = jest.fn();
      form.registerField("city", cityListener, { value: true });

      const session = form.beginEdit(["city"]);
      session.form.change("city", "London");

      // Main values are untouched.
      expect(form.getState().values).toEqual({
        name: "Alice",
        city: "Paris",
        nested: { zip: "75000" },
      });
      // Main field meta state is untouched.
      expect(form.getFieldState("city")?.value).toBe("Paris");
      // No extra main-form notifications were emitted for the tentative edit.
      expect(formListener).toHaveBeenCalledTimes(1);
      expect(cityListener).toHaveBeenCalledTimes(1);
      // onSubmit is never invoked for tentative edits.
      expect(onSubmit).not.toHaveBeenCalled();

      session.cancel();
      expect(form.getState().values.city).toBe("Paris");
      expect(formListener).toHaveBeenCalledTimes(1);
    });

    it("exposes the open-time values as the scratch form's initial values", () => {
      const form = createForm({
        initialValues: { name: "Alice", city: "Paris" },
        onSubmit: onSubmitMock,
      });
      const session = form.beginEdit(["city"]);
      expect(session.form.getState().values).toEqual({
        name: "Alice",
        city: "Paris",
      });
      expect(session.form.getState().pristine).toBe(true);

      session.form.change("city", "London");
      expect(session.form.getState().values.city).toBe("London");
      // The main form still shows the open-time value.
      expect(form.getState().values.city).toBe("Paris");
    });

    it("refuses to change any path that was not passed to beginEdit", () => {
      const form = createForm({
        initialValues: { name: "Alice", city: "Paris" },
        onSubmit: onSubmitMock,
      });
      const session = form.beginEdit(["city"]);

      expect(() => session.form.change("name", "Bob")).toThrow();
      expect(() => session.form.focus("name")).toThrow();
      expect(() => session.form.blur("name")).toThrow();
      expect(() =>
        session.form.registerField("name", jest.fn(), { value: true }),
      ).toThrow();
      expect(form.getState().values.name).toBe("Alice");

      // Editable paths keep working normally.
      expect(() => session.form.change("city", "London")).not.toThrow();
    });

    it("blocks initialize and does not forward whole-tree mutators", () => {
      const form = createForm({
        initialValues: { name: "Alice", city: "Paris" },
        onSubmit: onSubmitMock,
        mutators: {
          replace: (args, state) => {
            state.formState.values = { ...args[0] };
          },
        },
      });
      expect(Object.keys(form.mutators)).toContain("replace");

      const session = form.beginEdit(["city"]);
      session.form.change("city", "London");

      expect(() =>
        session.form.initialize({ name: "X", city: "Y" } as any),
      ).toThrow();

      // Mutators operate on the whole value tree rather than a single field
      // path, so they cannot honor the editable-path restriction and are not
      // forwarded to the scratch form.
      expect(Object.keys(session.form.mutators)).toEqual([]);
    });

    it("can reset tentative edits back to the open-time baseline", () => {
      const form = createForm({
        initialValues: { name: "Alice", city: "Paris" },
        onSubmit: onSubmitMock,
      });
      const session = form.beginEdit(["city"]);
      session.form.change("city", "London");
      expect(session.form.getState().values.city).toBe("London");

      session.form.reset();
      expect(session.form.getState().values).toEqual({
        name: "Alice",
        city: "Paris",
      });

      // Nothing ever reached the main form.
      expect(form.getState().values.city).toBe("Paris");
    });

    it("rejects nested or overlapping paths", () => {
      const form = createForm({ onSubmit: onSubmitMock });
      expect(() => form.beginEdit(["address", "address.city"])).toThrow();
      expect(() => form.beginEdit(["address.city", "address"])).toThrow();
    });

    it("only supports a single active session and no nesting", () => {
      const form = createForm({
        initialValues: { a: 1, b: 2 },
        onSubmit: onSubmitMock,
      });
      const session = form.beginEdit(["a"]);
      expect(() => form.beginEdit(["b"])).toThrow();

      session.cancel();
      // A new session can be opened once the previous one closed.
      expect(() => form.beginEdit(["b"])).not.toThrow();
    });

    it("cannot write to the main form through a closed session", async () => {
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
      });

      const cancelled = form.beginEdit(["a"]);
      cancelled.form.change("a", 100);
      cancelled.cancel();
      cancelled.form.change("a", 200);
      expect(form.getState().values.a).toBe(1);
      expect(await cancelled.commit()).toEqual({ status: "cancelled" });
      expect(form.getState().values.a).toBe(1);

      const committed = form.beginEdit(["a"]);
      committed.form.change("a", 300);
      await committed.commit();
      expect(form.getState().values.a).toBe(300);

      // Editing the scratch form after it closed has no effect on the main form.
      committed.form.change("a", 400);
      expect(form.getState().values.a).toBe(300);
      expect(await committed.commit()).toEqual({ status: "cancelled" });
      expect(form.getState().values.a).toBe(300);
    });
  });

  describe("cross-field validation", () => {
    it("runs the main form's record-level validation with non-edited values readable", async () => {
      const validate = jest.fn((values: any) => {
        if (values.max < values.min) {
          return { max: "max must be >= min" };
        }
        return undefined;
      });
      const form = createForm({
        initialValues: { min: 10, max: 20 },
        onSubmit: onSubmitMock,
        validate,
      });
      const session = form.beginEdit(["max"]);

      session.form.change("max", 5);
      const invalid = await session.commit();
      expect(invalid.status).toBe("invalid");
      expect(invalid.errors).toMatchObject({ max: "max must be >= min" });
      // The cross-field rule read `min`, which is not editable.
      expect(validate).toHaveBeenLastCalledWith(
        expect.objectContaining({ min: 10, max: 5 }),
      );
      // Nothing was written.
      expect(form.getState().values).toEqual({ min: 10, max: 20 });

      // The session stays usable after an invalid result.
      session.form.change("max", 15);
      const committed = await session.commit();
      expect(committed.status).toBe("committed");
      expect(form.getState().values).toEqual({ min: 10, max: 15 });
    });

    it("runs the main form's registered field-level validators without copying rules", async () => {
      const form = createForm({
        initialValues: { min: 10, max: 20 },
        onSubmit: onSubmitMock,
      });
      form.registerField(
        "max",
        jest.fn(),
        { error: true },
        {
          // Cross-field field validator: reads the non-editable `min` value.
          getValidator: () => (value: any, allValues: any) =>
            value < allValues.min ? "too low" : undefined,
        },
      );

      const session = form.beginEdit(["max"]);
      session.form.change("max", 3);
      const invalid = await session.commit();
      expect(invalid.status).toBe("invalid");
      expect(invalid.errors).toMatchObject({ max: "too low" });
      expect(form.getState().values.max).toBe(20);

      session.form.change("max", 30);
      const committed = await session.commit();
      expect(committed.status).toBe("committed");
      expect(form.getState().values).toEqual({ min: 10, max: 30 });
    });

    it("awaits async record-level validation during commit", async () => {
      const { fn: validate, deferreds } = createAsyncFn();
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
        validate,
      });
      await settleSetup(deferreds, undefined);

      const session = form.beginEdit(["a"]);
      // The scratch form's own construction-time validation.
      await settleSetup(deferreds, undefined);
      const callsBeforeEdit = validate.mock.calls.length;

      session.form.change("a", 2);
      // Live validation on the scratch form (not the commit yet).
      await settleSetup(deferreds, undefined);

      const commitPromise = session.commit();
      await flushMicrotasks();
      const commitValidation = deferreds[deferreds.length - 1];
      expect(validate.mock.calls.length).toBeGreaterThan(callsBeforeEdit);

      commitValidation.resolve({ a: "async error" });
      const result = await commitPromise;
      expect(result.status).toBe("invalid");
      expect(result.errors).toEqual({ a: "async error" });
      expect(form.getState().values.a).toBe(1);
    });

    it("awaits async field-level validation during commit", async () => {
      const deferreds: Deferred<any>[] = [];
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
      });
      form.registerField(
        "a",
        jest.fn(),
        { error: true },
        {
          getValidator: () => () => {
            const deferred = createDeferred<any>();
            deferreds.push(deferred);
            return deferred.promise;
          },
        },
      );
      await flushMicrotasks();

      const session = form.beginEdit(["a"]);
      session.form.change("a", 2);
      const commitPromise = session.commit();
      await flushMicrotasks();

      const fieldValidation = deferreds[deferreds.length - 1];
      fieldValidation.resolve("field async error");
      const result = await commitPromise;
      expect(result.status).toBe("invalid");
      expect(result.errors).toEqual({ a: "field async error" });
      expect(form.getState().values.a).toBe(1);
    });

    it("keeps live validation working on the scratch form through its subscriptions", () => {
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
        validate: (values: any) =>
          values.a === 2 ? { a: "no two" } : undefined,
      });
      const session = form.beginEdit(["a"]);
      const scratchListener = jest.fn();
      session.form.registerField("a", scratchListener, {
        value: true,
        error: true,
      });

      session.form.change("a", 2);
      const last =
        scratchListener.mock.calls[scratchListener.mock.calls.length - 1][0];
      expect(last.value).toBe(2);
      expect(last.error).toBe("no two");

      // Main form still has no idea any of this happened.
      expect(form.getState().values.a).toBe(1);
    });

    it("lets a valid field-level rule take precedence over a record-level error", async () => {
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
        // Record-level flags every value, but the field rule should win.
        validate: () => ({ a: "record error" }),
      });
      form.registerField(
        "a",
        jest.fn(),
        { error: true },
        { getValidator: () => () => undefined },
      );
      const session = form.beginEdit(["a"]);
      session.form.change("a", 2);
      const result = await session.commit();
      expect(result.status).toBe("committed");
      expect(form.getState().values.a).toBe(2);
    });

    it("publishes live form-level validation state to scratch form subscribers", () => {
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
        validate: (values: any) =>
          values.a < 0 ? { a: "negative" } : undefined,
      });
      const session = form.beginEdit(["a"]);
      const states: any[] = [];
      session.form.subscribe((state) => states.push(state), {
        values: true,
        invalid: true,
        errors: true,
      });

      session.form.change("a", -5);
      const latest = states[states.length - 1];
      expect(latest.values.a).toBe(-5);
      expect(latest.invalid).toBe(true);
      expect(latest.errors).toEqual({ a: "negative" });

      session.form.change("a", 5);
      const fixed = states[states.length - 1];
      expect(fixed.invalid).toBe(false);
    });
  });

  describe("conflicts", () => {
    it("reports conflicts and performs zero writes when an edited path changed externally", async () => {
      const form = createForm({
        initialValues: { a: 1, b: 2 },
        onSubmit: onSubmitMock,
      });
      const session = form.beginEdit(["a", "b"]);
      session.form.change("a", 100);
      session.form.change("b", 200);

      // Another actor changes an edited path on the main form.
      form.change("a", 999);

      const result = await session.commit();
      expect(result.status).toBe("conflict");
      expect(result.conflicts).toEqual(["a"]);
      // Neither edited path was written: no partial save.
      expect(form.getState().values).toEqual({ a: 999, b: 2 });

      // A conflict leaves the session usable; cancelling still works.
      session.cancel();
      expect(form.getState().values).toEqual({ a: 999, b: 2 });
    });

    it("detects conflicts on nested paths via Object.is identity", async () => {
      const address = { city: "Paris", zip: "75000" };
      const form = createForm({
        initialValues: { name: "Alice", address },
        onSubmit: onSubmitMock,
      });
      const session = form.beginEdit(["address.zip"]);
      session.form.change("address.zip", "10000");

      // External edit to a sibling key replaces the nested object reference,
      // but must not conflict with the edited zip.
      form.change("address.city", "Lyon");
      const noConflict = await session.commit();
      expect(noConflict.status).toBe("committed");
      expect(form.getState().values.address).toEqual({
        city: "Lyon",
        zip: "10000",
      });
    });

    it("can recover after a conflict once the main value returns to the baseline", async () => {
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
      });
      const session = form.beginEdit(["a"]);
      session.form.change("a", 100);

      form.change("a", 999);
      const conflict = await session.commit();
      expect(conflict.status).toBe("conflict");

      // The external actor restores the open-time value; the same edit now
      // applies cleanly without losing the user's tentative change.
      form.change("a", 1);
      const recovered = await session.commit();
      expect(recovered.status).toBe("committed");
      expect(form.getState().values.a).toBe(100);
    });
  });

  describe("preserving unedited paths", () => {
    it("keeps external changes to paths the session did not edit", async () => {
      const formListener = jest.fn();
      const form = createForm({
        initialValues: { a: 1, b: 2, c: 3 },
        onSubmit: onSubmitMock,
      });
      form.subscribe(formListener, { values: true });

      const session = form.beginEdit(["a"]);
      session.form.change("a", 100);

      // External change to a non-edited path while the session is open.
      form.change("b", 20);

      const result = await session.commit();
      expect(result.status).toBe("committed");
      expect(form.getState().values).toEqual({ a: 100, b: 20, c: 3 });

      // Main subscribers only ever receive the complete merged version, never
      // a partial one.
      const latest =
        formListener.mock.calls[formListener.mock.calls.length - 1][0];
      expect(latest.values).toEqual({ a: 100, b: 20, c: 3 });
    });

    it("commits nothing when no path was actually changed", async () => {
      const onSubmit = jest.fn(onSubmitMock);
      const form = createForm({
        initialValues: { a: 1, b: 2 },
        onSubmit,
      });
      const session = form.beginEdit(["a"]);
      const result = await session.commit();
      expect(result.status).toBe("committed");
      expect(form.getState().values).toEqual({ a: 1, b: 2 });

      // Session is closed after committing.
      expect(await session.commit()).toEqual({ status: "cancelled" });
    });

    it("merges several edited sibling paths in one atomic notification", async () => {
      const formListener = jest.fn();
      const form = createForm({
        initialValues: { address: { city: "Paris", zip: "75000" }, keep: true },
        onSubmit: onSubmitMock,
      });
      form.subscribe(formListener, { values: true });
      const initialNotifications = formListener.mock.calls.length;

      const session = form.beginEdit(["address.city", "address.zip"]);
      session.form.change("address.city", "London");
      session.form.change("address.zip", "EC1");

      const result = await session.commit();
      expect(result.status).toBe("committed");
      expect(form.getState().values).toEqual({
        address: { city: "London", zip: "EC1" },
        keep: true,
      });

      // The main form received exactly one new (complete) version for both paths.
      expect(formListener.mock.calls.length).toBe(initialNotifications + 1);
      expect(
        formListener.mock.calls[formListener.mock.calls.length - 1][0].values,
      ).toEqual({
        address: { city: "London", zip: "EC1" },
        keep: true,
      });
    });
  });

  describe("async commit races", () => {
    it("re-validates the newest candidate when edited again while waiting", async () => {
      const { fn: validate, deferreds } = createAsyncFn();
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
        validate,
      });
      await settleSetup(deferreds, undefined);

      const session = form.beginEdit(["a"]);
      await settleSetup(deferreds, undefined); // scratch construction validation

      session.form.change("a", 100);
      await settleSetup(deferreds, undefined); // live scratch validation

      const commitPromise = session.commit();
      await flushMicrotasks();
      const firstCommitValidation = deferreds[deferreds.length - 1];
      expect(validate.mock.calls[validate.mock.calls.length - 1][0].a).toBe(
        100,
      );

      // Edit again while the commit validation is still pending.
      session.form.change("a", 200);

      // A stale "valid" result for the old candidate must not pass.
      firstCommitValidation.resolve(undefined);
      await flushMicrotasks();
      const secondCommitValidation = deferreds[deferreds.length - 1];
      expect(validate.mock.calls[validate.mock.calls.length - 1][0].a).toBe(
        200,
      );
      expect(form.getState().values.a).toBe(1);

      secondCommitValidation.resolve({ a: "new value invalid" });
      const result: EditSessionCommitResult = await commitPromise;
      expect(result.status).toBe("invalid");
      expect(result.errors).toEqual({ a: "new value invalid" });
      expect(form.getState().values.a).toBe(1);
    });

    it("re-checks conflicts and re-validates when the main form changes while waiting", async () => {
      const { fn: validate, deferreds } = createAsyncFn();
      const form = createForm({
        initialValues: { a: 1, b: 2 },
        onSubmit: onSubmitMock,
        validate,
      });
      await settleSetup(deferreds, undefined);

      const session = form.beginEdit(["a"]);
      await settleSetup(deferreds, undefined);
      session.form.change("a", 100);
      await settleSetup(deferreds, undefined);

      const commitPromise = session.commit();
      await flushMicrotasks();
      const commitValidation = deferreds[deferreds.length - 1];

      // Main form changes the edited path while validation is in flight.
      form.change("a", 999);
      const mainFormValidation = deferreds[deferreds.length - 1];

      // The awaited result is stale and the path now conflicts on the main form.
      commitValidation.resolve(undefined);
      mainFormValidation.resolve(undefined);
      const result = await commitPromise;
      expect(result.status).toBe("conflict");
      expect(result.conflicts).toEqual(["a"]);
      expect(form.getState().values.a).toBe(999);
    });

    it("can still commit after fixing an edit that was invalid during a wait", async () => {
      const { fn: validate, deferreds } = createAsyncFn();
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
        validate,
      });
      await settleSetup(deferreds, undefined);

      const session = form.beginEdit(["a"]);
      await settleSetup(deferreds, undefined);
      session.form.change("a", 100);
      await settleSetup(deferreds, undefined);

      const commitPromise = session.commit();
      await flushMicrotasks();
      const firstCommitValidation = deferreds[deferreds.length - 1];

      session.form.change("a", 200);
      firstCommitValidation.resolve({ a: "stale error" });
      await flushMicrotasks();

      const secondCommitValidation = deferreds[deferreds.length - 1];
      secondCommitValidation.resolve(undefined);
      const result = await commitPromise;
      expect(result.status).toBe("committed");
      expect(form.getState().values.a).toBe(200);
    });

    it("resolves a cancelled commit as cancelled and ignores late validation errors", async () => {
      const { fn: validate, deferreds } = createAsyncFn();
      const form = createForm({
        initialValues: { a: 1, b: 2 },
        onSubmit: onSubmitMock,
        validate,
      });
      await settleSetup(deferreds, undefined);

      const session = form.beginEdit(["a"]);
      await settleSetup(deferreds, undefined);
      session.form.change("a", 100);
      await settleSetup(deferreds, undefined);

      const commitPromise = session.commit();
      await flushMicrotasks();
      const commitValidation = deferreds[deferreds.length - 1];

      // Cancellation takes effect immediately.
      session.cancel();
      expect(form.getState().values.a).toBe(1);

      // The late validation result (even an error) cannot reach the main form.
      commitValidation.resolve({ a: "late error" });
      const result = await commitPromise;
      expect(result.status).toBe("cancelled");
      expect(form.getState().values).toEqual({ a: 1, b: 2 });
      expect(form.getState().errors).toEqual({});

      // The late error must not leak into a subsequently opened session.
      const next = form.beginEdit(["b"]);
      await settleSetup(deferreds, undefined);
      expect(next.form.getState().values).toEqual({ a: 1, b: 2 });
      expect(next.form.getState().errors).toEqual({});
      next.cancel();
    });

    it("makes a second commit call share the in-flight run", async () => {
      const { fn: validate, deferreds } = createAsyncFn();
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
        validate,
      });
      await settleSetup(deferreds, undefined);

      const session = form.beginEdit(["a"]);
      await settleSetup(deferreds, undefined);
      session.form.change("a", 100);
      await settleSetup(deferreds, undefined);

      const first = session.commit();
      const second = session.commit();
      expect(second).toBe(first);
      await flushMicrotasks();

      // Exactly one commit-time validation was started.
      const commitValidation = deferreds[deferreds.length - 1];
      commitValidation.resolve(undefined);
      const [r1, r2] = await Promise.all([first, second]);
      expect(r1.status).toBe("committed");
      expect(r2.status).toBe("committed");
      expect(form.getState().values.a).toBe(100);
    });
  });

  describe("commit then submit", () => {
    it("writes the merged values and lets the main form submit them afterwards", async () => {
      const onSubmit = jest.fn(onSubmitMock);
      const form = createForm({
        initialValues: { name: "Alice", city: "Paris", tags: ["x"] },
        onSubmit,
      });
      const session = form.beginEdit(["city"]);
      session.form.change("city", "London");

      const result = await session.commit();
      expect(result.status).toBe("committed");
      expect(result.values).toEqual({
        name: "Alice",
        city: "London",
        tags: ["x"],
      });
      expect(form.getState().values).toEqual({
        name: "Alice",
        city: "London",
        tags: ["x"],
      });

      // onSubmit never ran during the session; now the main form submits the
      // final, complete values.
      expect(onSubmit).not.toHaveBeenCalled();
      await form.submit();
      expect(onSubmit).toHaveBeenCalledTimes(1);
      expect(onSubmit.mock.calls[0][0]).toEqual({
        name: "Alice",
        city: "London",
        tags: ["x"],
      });
    });

    it("supports opening another session after a successful commit", async () => {
      const form = createForm({
        initialValues: { a: 1 },
        onSubmit: onSubmitMock,
      });
      const first = form.beginEdit(["a"]);
      first.form.change("a", 2);
      await first.commit();
      expect(form.getState().values.a).toBe(2);

      const second = form.beginEdit(["a"]);
      // The new session is seeded from the main form's latest values.
      expect(second.form.getState().values.a).toBe(2);
      second.form.change("a", 3);
      await second.commit();
      expect(form.getState().values.a).toBe(3);
    });
  });
});
