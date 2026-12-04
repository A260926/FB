import createForm from "./FinalForm";

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

interface Deferred<T> {
  promise: Promise<T>;
  resolve: (value: T) => void;
  reject: (error?: any) => void;
}

const deferred = <T = any>(): Deferred<T> => {
  let resolve!: (value: T) => void;
  let reject!: (error?: any) => void;
  const promise = new Promise<T>((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
};

const makeForm = (config: any = {}) =>
  createForm({
    onSubmit: () => undefined,
    ...config,
  });

describe("FinalForm.edit-session", () => {
  it("should not leak temporary values to the main form's state, fields, subscribers or onSubmit", () => {
    const onSubmit = jest.fn();
    const form = createForm({
      onSubmit,
      initialValues: { name: "Ann", email: "ann@example.com", role: "admin" },
    });

    const formSpy = jest.fn();
    form.subscribe(formSpy, { values: true, dirty: true });
    const nameField = jest.fn();
    const emailField = jest.fn();
    form.registerField("name", nameField, {
      value: true,
      dirty: true,
      modified: true,
    });
    form.registerField("email", emailField, { value: true, dirty: true });

    const session = form.beginEdit(["name"]);
    session.form.registerField("name", () => {}, { value: true, dirty: true });

    session.form.change("name", "Bob");

    // The session's own form sees the temporary value...
    expect(session.form.getFieldState("name").value).toBe("Bob");
    expect(session.form.getState().values.name).toBe("Bob");

    // ...but the main form and its subscribers/fields do not.
    expect(form.getState().values.name).toBe("Ann");
    expect(form.getFieldState("name").value).toBe("Ann");
    expect(formSpy).toHaveBeenCalledTimes(1);
    expect(formSpy).toHaveBeenCalledWith({
      values: { name: "Ann", email: "ann@example.com", role: "admin" },
      dirty: false,
    });
    expect(nameField).toHaveBeenCalledTimes(1);
    expect(nameField.mock.calls[0][0].value).toBe("Ann");
    expect(nameField.mock.calls[0][0].modified).toBe(false);
    expect(emailField).toHaveBeenCalledTimes(1);
    expect(emailField.mock.calls[0][0].value).toBe("ann@example.com");
    expect(onSubmit).not.toHaveBeenCalled();

    // Cancelling never writes.
    session.cancel();
    expect(form.getState().values.name).toBe("Ann");
    expect(onSubmit).not.toHaveBeenCalled();
  });

  it("should use the main form's form-level cross-field rules on commit", async () => {
    const form = makeForm({
      initialValues: { password: "", confirm: "" },
      validate: (values) => {
        const errors: any = {};
        if (values.password !== values.confirm) {
          errors.confirm = "Passwords do not match";
        }
        return errors;
      },
    });

    ["password", "confirm", "note"].forEach((name) => {
      form.registerField(name, () => {}, { error: true, value: true });
    });

    const session = form.beginEdit(["password", "confirm"]);
    session.form.change("password", "secret");
    session.form.change("confirm", "secret");

    // No validation rules were copied into the session; commit uses the main
    // form's `validate`.
    const result = await session.commit();
    expect(result.status).toBe("committed");
    expect(form.getState().values.password).toBe("secret");
    expect(form.getState().values.confirm).toBe("secret");

    // A cross-field failure makes the commit invalid and writes nothing.
    const session2 = form.beginEdit(["password", "confirm"]);
    session2.form.change("password", "secret");
    session2.form.change("confirm", "mismatch");

    const invalid = await session2.commit();
    expect(invalid.status).toBe("invalid");
    if (invalid.status === "invalid") {
      expect(invalid.errors).toEqual({ confirm: "Passwords do not match" });
    }
    expect(form.getState().values.confirm).toBe("secret");

    // The session stays open after `invalid` and can be corrected.
    expect(session2.form.getState().values.confirm).toBe("mismatch");
    session2.form.change("confirm", "secret");
    const retry = await session2.commit();
    expect(retry.status).toBe("committed");
    expect(form.getState().values.confirm).toBe("secret");
  });

  it("should reuse field-level validators registered on the main form", async () => {
    const form = makeForm({ initialValues: { username: "old", age: 10 } });
    form.registerField(
      "username",
      () => {},
      { error: true, value: true },
      {
        getValidator: () => (value: string) => (value ? undefined : "Required"),
      },
    );
    form.registerField(
      "age",
      () => {},
      { error: true, value: true },
      {
        getValidator: () => (value: number) =>
          value >= 18 ? undefined : "Too young",
      },
    );

    const session = form.beginEdit(["username"]);
    session.form.change("username", "");

    const result = await session.commit();
    expect(result.status).toBe("invalid");
    if (result.status === "invalid") {
      // Both the edited field and the untouched registered field are checked.
      expect(result.errors).toEqual({ username: "Required", age: "Too young" });
    }
    expect(form.getState().values.username).toBe("old");

    // A validator for a non-edited path still applies to the candidate.
    session.form.change("username", "fresh");
    const second = await session.commit();
    expect(second.status).toBe("invalid");
    if (second.status === "invalid") {
      expect(second.errors).toEqual({ age: "Too young" });
    }
    expect(form.getState().values.username).toBe("old");
    session.cancel();
  });

  it("should report a conflict and write nothing when an edited path changed on the main form", async () => {
    const form = makeForm({
      initialValues: { name: "Ann", email: "ann@example.com", role: "admin" },
    });

    const session = form.beginEdit(["name"]);
    session.form.change("name", "Bob");

    const formSpy = jest.fn();
    form.subscribe(formSpy, { values: true, dirty: true });

    // External edit of the same path after the session opened.
    form.change("name", "Carol");
    expect(form.getState().values.name).toBe("Carol");

    const result = await session.commit();
    expect(result.status).toBe("conflict");
    if (result.status === "conflict") {
      expect(result.conflicts).toEqual(["name"]);
    }
    // Zero writes for the entire session: name is still Carol, not Bob.
    expect(form.getState().values.name).toBe("Carol");
    expect(form.getState().values.email).toBe("ann@example.com");
    expect(formSpy).toHaveBeenCalledTimes(2);

    // The session can be cancelled after a conflict.
    session.cancel();
    expect(form.getState().values.name).toBe("Carol");
  });

  it("should preserve external changes to non-edited paths", async () => {
    const form = makeForm({
      initialValues: {
        profile: { name: "Ann", email: "ann@example.com" },
        role: "admin",
      },
    });

    const session = form.beginEdit(["profile.name"]);

    // Change an unedited path externally.
    form.change("profile.email", "new@example.com");

    session.form.change("profile.name", "Bob");

    const result = await session.commit();
    expect(result.status).toBe("committed");
    expect(form.getState().values.profile).toEqual({
      name: "Bob",
      email: "new@example.com",
    });
    expect(form.getState().values.role).toBe("admin");
  });

  it("should not report a conflict for an editable path that was never actually edited", async () => {
    const form = makeForm({
      initialValues: { name: "Ann", email: "ann@example.com" },
    });
    const session = form.beginEdit(["name", "email"]);

    // `email` is editable but never touched.
    form.change("email", "changed@example.com");
    session.form.change("name", "Bob");

    const result = await session.commit();
    expect(result.status).toBe("committed");
    expect(form.getState().values).toEqual({
      name: "Bob",
      email: "changed@example.com",
    });
  });

  it("should revalidate the newest candidate when the session is edited during async validation", async () => {
    const pending: { values: any; resolve: (errors: any) => void }[] = [];
    const form = makeForm({
      initialValues: { name: "Ann", email: "ann@example.com" },
      validate: (values) =>
        new Promise((resolve) => {
          pending.push({ values: { ...values }, resolve });
        }),
    });

    form.registerField("name", () => {}, { error: true, value: true });

    const session = form.beginEdit(["name"]);
    session.form.change("name", "valid-first");

    const commitPromise = session.commit();
    await sleep(0);

    const firstAttempts = pending.splice(0, pending.length);
    expect(firstAttempts.length).toBeGreaterThan(0);
    firstAttempts.forEach(({ values }) => {
      expect(values.name === "valid-first" || values.name === "Ann").toBe(true);
    });
    const commitAttempt = firstAttempts.find(
      ({ values }) => values.name === "valid-first",
    );
    expect(commitAttempt).toBeDefined();

    // While the async validation is pending, the user edits again, making the
    // candidate invalid.
    session.form.change("name", "invalid");
    await sleep(0);

    // The first validation resolves cleanly; the commit must not accept the
    // stale result and must revalidate the newest candidate.
    firstAttempts.forEach(({ resolve }) => resolve({}));
    await sleep(0);

    const retryAttempts = pending.splice(0, pending.length);
    expect(retryAttempts.some(({ values }) => values.name === "invalid")).toBe(
      true,
    );
    retryAttempts.forEach(({ resolve }) => resolve({ name: "Invalid name" }));

    const result = await commitPromise;

    expect(result.status).toBe("invalid");
    if (result.status === "invalid") {
      expect(result.errors).toEqual({ name: "Invalid name" });
    }
    expect(form.getState().values.name).toBe("Ann");
  });

  it("should detect a conflict caused by a main-form change during async validation", async () => {
    const gate = deferred<any>();
    const form = makeForm({
      initialValues: { name: "Ann", email: "ann@example.com" },
      validate: () => gate.promise,
    });

    const session = form.beginEdit(["name"]);
    session.form.change("name", "Bob");

    const commitPromise = session.commit();
    await sleep(0);

    // The main form changes `name` while validation is in flight.
    form.change("name", "Carol");
    gate.resolve({});

    const result = await commitPromise;
    expect(result.status).toBe("conflict");
    if (result.status === "conflict") {
      expect(result.conflicts).toEqual(["name"]);
    }
    expect(form.getState().values.name).toBe("Carol");
  });

  it("should resolve an in-flight commit as cancelled and ignore its late validation", async () => {
    const gate = deferred<any>();
    const form = makeForm({
      initialValues: { name: "Ann", email: "ann@example.com" },
      validate: () => gate.promise,
    });

    const formSpy = jest.fn();
    form.subscribe(formSpy, { values: true });

    const session = form.beginEdit(["name"]);
    session.form.change("name", "Bob");

    const commitPromise = session.commit();
    await sleep(0);

    session.cancel();
    const result = await commitPromise;
    expect(result.status).toBe("cancelled");
    expect(form.getState().values.name).toBe("Ann");
    expect(formSpy).toHaveBeenCalledTimes(1);

    // The late validation result must not be applied to the main form...
    gate.resolve({});
    await sleep(0);
    await sleep(0);
    expect(form.getState().values.name).toBe("Ann");

    // ...nor leak into the next edit session.
    const next = form.beginEdit(["name"]);
    next.form.change("name", "Dave");
    const nextResult = await next.commit();
    expect(nextResult.status).toBe("committed");
    expect(form.getState().values.name).toBe("Dave");
  });

  it("should disallow nested sessions and reject edits outside the declared paths", () => {
    const form = makeForm({
      initialValues: { name: "Ann", email: "ann@example.com" },
    });
    const session = form.beginEdit(["name"]);

    expect(() => form.beginEdit(["email"])).toThrow();
    expect(() => form.beginEdit(["name", "name.first"])).toThrow();
    expect(() => session.form.change("email", "x")).toThrow();

    session.cancel();

    // A new session is possible once the previous one is closed.
    const second = form.beginEdit(["email"]);
    expect(() => second.form.change("email", "x")).not.toThrow();
    second.cancel();
  });

  it("should reject edits after the session has been closed", () => {
    const form = makeForm({ initialValues: { name: "Ann" } });
    const session = form.beginEdit(["name"]);
    session.cancel();
    expect(() => session.form.change("name", "Bob")).toThrow();
    expect(form.getState().values.name).toBe("Ann");
  });

  it("should restrict edits made through session field bindings to declared paths", () => {
    const form = makeForm({
      initialValues: { name: "Ann", email: "ann@example.com" },
    });
    const session = form.beginEdit(["name"]);

    const fieldSpy = jest.fn();
    session.form.registerField("name", fieldSpy, { value: true });
    const { change } = fieldSpy.mock.calls[0][0];

    expect(() => change("Bob")).not.toThrow();
    expect(session.form.getState().values.name).toBe("Bob");

    // A field binding to an uneditable path is rejected when used.
    const emailSpy = jest.fn();
    session.form.registerField("email", emailSpy, { value: true });
    const emailChange = emailSpy.mock.calls[0][0].change;
    expect(() => emailChange("x@example.com")).toThrow();
    expect(session.form.getState().values.email).toBe("ann@example.com");

    session.cancel();
  });

  it("should support nested paths including array indices", async () => {
    const form = makeForm({
      initialValues: {
        items: [
          { name: "one", qty: 1 },
          { name: "two", qty: 2 },
        ],
        untouched: "kept",
      },
    });

    const session = form.beginEdit(["items[0].name", "items[1].qty"]);
    expect(() => session.form.change("items[0].name", "ONE")).not.toThrow();
    expect(() => session.form.change("items[1].qty", 20)).not.toThrow();

    const result = await session.commit();
    expect(result.status).toBe("committed");
    expect(form.getState().values).toEqual({
      items: [
        { name: "ONE", qty: 1 },
        { name: "two", qty: 20 },
      ],
      untouched: "kept",
    });
  });

  it("should treat sibling and cross-level paths as mutually exclusive", async () => {
    const form = makeForm({
      initialValues: { a: { b: 1, c: 2 } },
    });
    // `a.b` is deeper than a sibling `a`, so this must be rejected.
    expect(() => form.beginEdit(["a", "a.b"])).toThrow();
    // No session was created by the failed attempt, so a valid one can open.
    const session = form.beginEdit(["a.b", "a.c"]);
    session.form.change("a.b", 10);
    session.form.change("a.c", 20);
    const result = await session.commit();
    expect(result.status).toBe("committed");
    expect(form.getState().values.a).toEqual({ b: 10, c: 20 });
  });

  it("should preserve external sibling changes when editing inside a declared subtree", async () => {
    const form = makeForm({
      initialValues: { profile: { name: "Ann", email: "ann@example.com" } },
    });
    // The whole profile subtree is editable...
    const session = form.beginEdit(["profile"]);

    // ...but only the name is actually touched in the session.
    session.form.change("profile.name", "Bob");
    // Meanwhile the main form changes a sibling inside the same subtree.
    form.change("profile.email", "external@example.com");

    const result = await session.commit();
    expect(result.status).toBe("committed");
    expect(form.getState().values.profile).toEqual({
      name: "Bob",
      email: "external@example.com",
    });
  });

  it("should detect a conflict when the same nested path changes externally", async () => {
    const form = makeForm({
      initialValues: { profile: { name: "Ann", email: "ann@example.com" } },
    });
    const session = form.beginEdit(["profile"]);
    session.form.change("profile.name", "Bob");
    form.change("profile.name", "Carol");

    const result = await session.commit();
    expect(result.status).toBe("conflict");
    if (result.status === "conflict") {
      expect(result.conflicts).toEqual(["profile.name"]);
    }
    expect(form.getState().values.profile.name).toBe("Carol");
  });

  it("should notify main form subscribers once with the complete new values after a successful commit", async () => {
    const onSubmit = jest.fn();
    const form = createForm({
      onSubmit,
      initialValues: { name: "Ann", email: "ann@example.com", role: "admin" },
      validate: (values) =>
        values.email === "ann@example.com"
          ? undefined
          : { email: "Email must not change" },
    });

    const formSpy = jest.fn();
    form.subscribe(formSpy, { values: true });
    const nameField = jest.fn();
    form.registerField("name", nameField, { value: true, modified: true });

    // An external change to a non-edited path must be preserved.
    form.change("role", "editor");
    expect(formSpy).toHaveBeenCalledTimes(2);

    const session = form.beginEdit(["name", "email"]);
    session.form.change("name", "Bob");

    const result = await session.commit();
    expect(result.status).toBe("committed");
    if (result.status === "committed") {
      expect(result.values).toEqual({
        name: "Bob",
        email: "ann@example.com",
        role: "editor",
      });
    }

    // Exactly one notification, containing the complete new values.
    expect(formSpy).toHaveBeenCalledTimes(3);
    expect(formSpy.mock.calls[2][0].values).toEqual({
      name: "Bob",
      email: "ann@example.com",
      role: "editor",
    });
    expect(form.getState().values).toEqual({
      name: "Bob",
      email: "ann@example.com",
      role: "editor",
    });
    expect(form.getFieldState("name").value).toBe("Bob");
    expect(onSubmit).not.toHaveBeenCalled();

    // The session is closed after a successful commit.
    expect(() => form.beginEdit(["role"])).not.toThrow();

    // A commit on the now-closed session never writes.
    const late = await session.commit();
    expect(late.status).toBe("cancelled");

    // The main form's submit sees exactly the committed values.
    expect(onSubmit).not.toHaveBeenCalled();
    await form.submit();
    expect(onSubmit).toHaveBeenCalledTimes(1);
    expect(onSubmit.mock.calls[0][0]).toEqual({
      name: "Bob",
      email: "ann@example.com",
      role: "editor",
    });
  });
});
