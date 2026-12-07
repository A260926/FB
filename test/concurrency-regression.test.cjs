"use strict";

const { test } = require("node:test");
const assert = require("node:assert/strict");
const { createForm } = require("../.build/index.js");

// Drain every queued microtask (validation chains are a few .then hops deep).
const flush = async (ticks = 40) => {
  for (let i = 0; i < ticks; i++) {
    await Promise.resolve();
  }
};

// A Promise whose settlement is controlled manually by the test.
function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

const noopSubmit = () => {};

test("username old->new: new result settles first while old Promise never returns; validationPending clears, validating stays, submit uses current value", async () => {
  const submitted = [];
  const dOld = deferred();
  const dNew = deferred();
  const formSnapshots = [];
  const usernameSnapshots = [];

  const form = createForm({
    onSubmit: (values) => submitted.push({ ...values }),
    initialValues: { username: "initial" },
  });
  form.subscribe(
    (s) => formSnapshots.push({ ...s }),
    { validationPending: true, validating: true },
  );
  form.registerField(
    "username",
    (s) => usernameSnapshots.push({ ...s }),
    { value: true, error: true, validating: true, validationPending: true },
    {
      validateFields: [],
      getValidator: () => (value) => {
        if (value === "old") return dOld.promise;
        if (value === "new") return dNew.promise;
        return undefined;
      },
    },
  );
  await flush();

  assert.equal(form.getState().validationPending, false);
  assert.equal(form.getFieldState("username").validationPending, false);

  form.change("username", "old");
  await flush();
  assert.equal(form.getFieldState("username").validating, true);
  assert.equal(form.getFieldState("username").validationPending, true);
  assert.equal(form.getState().validating, true);
  assert.equal(form.getState().validationPending, true);

  // Start a newer validation for the same field; it supersedes only the old
  // username job (same field generation bump).
  form.change("username", "new");
  await flush();
  assert.equal(form.getFieldState("username").validationPending, true);

  // The new value's check passes first. The old Promise is still outstanding.
  dNew.resolve(undefined);
  await flush();

  const fieldState = form.getFieldState("username");
  assert.equal(fieldState.error, undefined);
  assert.equal(fieldState.validationPending, false, "current work drained");
  assert.equal(fieldState.validating, true, "old Promise still pending");
  assert.equal(form.getState().validationPending, false);
  assert.equal(form.getState().validating, true);

  // Subscriptions carrying validationPending observed the true -> false toggle
  // while validating remained true.
  const pendingToggle = formSnapshots.findIndex(
    (s, i) => s.validationPending === true &&
      formSnapshots.slice(i + 1).some((later) => later.validationPending === false && later.validating === true),
  );
  assert.notEqual(pendingToggle, -1, "form subscription saw pending clear before validating cleared");
  assert.ok(
    usernameSnapshots.some(
      (s) => s.validationPending === false && s.validating === true && s.value === "new",
    ),
    "field subscription saw validationPending=false with validating=true for the new value",
  );

  // Submit must not wait on the superseded, never-settling old job.
  await form.submit();
  assert.deepEqual(submitted, [{ username: "new" }]);

  // The old request finally returns an error for the superseded value.
  dOld.resolve("username-old-taken");
  await flush();

  assert.equal(form.getFieldState("username").error, undefined);
  assert.equal(form.getState().errors.username, undefined);
  assert.equal(form.getState().validating, false);
  assert.equal(form.getFieldState("username").validating, false);
  assert.equal(form.getState().validationPending, false);
  assert.equal(submitted.length, 1, "late stale result must not trigger another submit");
});

test("independent username and inviteCode validations keep each other's results; an unrelated round cannot drop them", async () => {
  const submitted = [];
  const dUserOld = deferred();
  const dUserNew = deferred();
  const dInvite = deferred();
  const inviteSnapshots = [];

  const form = createForm({
    onSubmit: (values) => submitted.push({ ...values }),
    initialValues: { username: "u0", inviteCode: "i0" },
  });
  form.registerField(
    "username",
    () => {},
    { error: true, validationPending: true, validating: true },
    {
      validateFields: [],
      getValidator: () => (value) => {
        if (value === "user-old") return dUserOld.promise;
        if (value === "user-new") return dUserNew.promise;
        return undefined;
      },
    },
  );
  form.registerField(
    "inviteCode",
    (s) => inviteSnapshots.push({ ...s }),
    { error: true, validationPending: true, validating: true },
    {
      validateFields: [],
      getValidator: () => (value) => (value === "INVITE-X" ? dInvite.promise : undefined),
    },
  );
  await flush();

  form.change("username", "user-old");
  await flush();
  form.change("inviteCode", "INVITE-X");
  await flush();
  assert.equal(form.getFieldState("username").validationPending, true);
  assert.equal(form.getFieldState("inviteCode").validationPending, true);
  assert.equal(form.getState().validationPending, true);

  // Newer username round supersedes only the old username job.
  form.change("username", "user-new");
  await flush();
  dUserNew.resolve(undefined);
  await flush();

  assert.equal(form.getFieldState("username").error, undefined);
  assert.equal(form.getFieldState("username").validationPending, false);
  assert.equal(form.getFieldState("username").validating, true, "old username Promise still out");
  // The invite check is outside every username-scoped round: its work stays valid.
  const inviteState = form.getFieldState("inviteCode");
  assert.equal(inviteState.error, undefined);
  assert.equal(inviteState.validationPending, true, "invite work still valid");
  assert.equal(inviteState.validating, true);
  assert.equal(form.getState().validationPending, true, "form pending counts the invite job");

  // Invite resolves with an error; it must be merged even though later rounds ran.
  dInvite.resolve("INVITE_TAKEN");
  await flush();
  assert.equal(form.getFieldState("inviteCode").error, "INVITE_TAKEN");
  assert.equal(form.getState().errors.inviteCode, "INVITE_TAKEN");
  assert.equal(inviteSnapshots.at(-1).error, "INVITE_TAKEN");
  assert.equal(form.getFieldState("inviteCode").validationPending, false);
  // Only the stale username job remains outstanding.
  assert.equal(form.getState().validationPending, false);
  assert.equal(form.getState().validating, true);

  // Error state blocks submission.
  await form.submit();
  assert.equal(submitted.length, 0);
  assert.equal(form.getState().submitFailed, true);
  assert.equal(form.getFieldState("inviteCode").touched, true);

  // Late stale username error must not overwrite the current (clean) username.
  dUserOld.resolve("USER_OLD_ERROR");
  await flush();
  assert.equal(form.getFieldState("username").error, undefined);
  assert.equal(form.getState().errors.username, undefined);
  assert.equal(form.getState().errors.inviteCode, "INVITE_TAKEN");
  assert.equal(form.getState().validating, false);
});

test("password change re-validates confirm through validateFields; the old confirm result cannot write back and the new round gates submit", async () => {
  const submitted = [];
  const dConfirmOld = deferred();
  const dConfirmNew = deferred();
  let confirmValidatorCalls = 0;
  const confirmSnapshots = [];

  const form = createForm({
    onSubmit: (values) => submitted.push({ ...values }),
    initialValues: { password: "pw1", confirm: "pw1" },
  });
  form.registerField("password", () => {}, { value: true }, {
    validateFields: ["confirm"],
  });
  form.registerField(
    "confirm",
    (s) => confirmSnapshots.push({ ...s }),
    { error: true, validating: true, validationPending: true, value: true },
    {
      validateFields: [],
      getValidator: () => (value, values) => {
        confirmValidatorCalls++;
        if (values.password === "pw1" && value === "match-old") {
          return dConfirmOld.promise;
        }
        if (values.password === "pw2") {
          return dConfirmNew.promise;
        }
        return value === values.password ? undefined : "mismatch";
      },
    },
  );
  await flush();
  const callsAfterRegister = confirmValidatorCalls;

  // User edits the confirmation against the old password; slow check starts.
  form.change("confirm", "match-old");
  await flush();
  assert.equal(form.getFieldState("confirm").validating, true);
  assert.equal(form.getFieldState("confirm").validationPending, true);

  // Password change uses the existing selection rule: validate ['confirm','password'].
  form.change("password", "pw2");
  await flush();
  assert.ok(confirmValidatorCalls > callsAfterRegister, "confirm validator re-run via validateFields");
  const revalidated = form.getFieldState("confirm");
  assert.equal(revalidated.value, "match-old");
  assert.equal(revalidated.validationPending, true, "new confirm generation in flight");
  assert.equal(revalidated.validating, true);

  // Submit waits on the CURRENT confirm round (validationPending), not the old one.
  const submitPromise = form.submit();
  await flush(5);
  assert.equal(submitted.length, 0, "submit blocked while latest confirm validation pending");
  assert.equal(form.getState().validationPending, true);

  // New confirm check resolves cleanly; submit barrier releases and submits.
  dConfirmNew.resolve(undefined);
  await flush();
  await submitPromise;
  assert.deepEqual(submitted, [{ password: "pw2", confirm: "match-old" }]);
  assert.equal(form.getFieldState("confirm").error, undefined);
  assert.equal(form.getFieldState("confirm").validationPending, false);
  // The old confirm Promise is still outstanding, so validating stays true.
  assert.equal(form.getFieldState("confirm").validating, true);

  // Old confirm result arrives late for the superseded generation.
  dConfirmOld.resolve("OLD_CONFIRM_MISMATCH");
  await flush();
  assert.equal(form.getFieldState("confirm").error, undefined);
  assert.equal(form.getState().errors.confirm, undefined);
  assert.ok(
    confirmSnapshots.at(-1).error === undefined,
    "subscriber never received the stale confirm error",
  );
  assert.equal(form.getFieldState("confirm").validating, false);
  assert.equal(submitted.length, 1);
});

test("latest async form-level validate round blocks submit; a stale form result is discarded", async () => {
  const submitted = [];
  const dForm1 = deferred();
  const dForm2 = deferred();
  let validateCalls = 0;

  const form = createForm({
    onSubmit: (values) => submitted.push({ ...values }),
    initialValues: { name: "a" },
    validate: () => {
      validateCalls++;
      if (validateCalls === 1) return dForm1.promise;
      if (validateCalls === 2) return dForm2.promise;
      return {};
    },
  });
  await flush();
  assert.equal(validateCalls, 1);
  assert.equal(form.getState().validationPending, true);

  // Registering a validator-less field does not re-run form validate.
  form.registerField("name", () => {}, { value: true });
  await flush();
  assert.equal(validateCalls, 1);

  // A change triggers a fresh full form validation round.
  form.change("name", "b");
  await flush();
  assert.equal(validateCalls, 2);
  assert.equal(form.getState().validationPending, true, "latest form round current");
  assert.equal(form.getState().validating, true);

  const submitPromise = form.submit();
  await flush(5);
  assert.equal(submitted.length, 0);

  // Latest round resolves with a field error -> recursive submit is blocked.
  dForm2.resolve({ name: "FORM_LATE_ERROR" });
  await flush();
  await submitPromise;
  assert.equal(submitted.length, 0);
  assert.equal(form.getState().errors.name, "FORM_LATE_ERROR");
  assert.equal(form.getState().submitFailed, true);
  assert.equal(form.getState().validationPending, false);

  // Older form round resolves later with a conflicting result.
  dForm1.resolve({ name: "FORM_OLD_ERROR" });
  await flush();
  assert.equal(form.getState().errors.name, "FORM_LATE_ERROR");
  assert.equal(form.getState().validating, false);
});

test("late result from a previous instance of an unregistered then re-registered same-name field cannot reach the new instance", async () => {
  const dOld = deferred();
  const newSnapshots = [];
  const form = createForm({
    onSubmit: noopSubmit,
    initialValues: { name: "init" },
  });
  const unregister = form.registerField(
    "name",
    () => {},
    { error: true, validationPending: true },
    {
      getValidator: () => (value) => (value === "slow" ? dOld.promise : undefined),
    },
  );
  await flush();

  form.change("name", "slow");
  await flush();
  assert.equal(form.getFieldState("name").validationPending, true);

  unregister();
  await flush();
  assert.equal(form.getFieldState("name"), undefined);

  // Re-register the same name with a brand-new instance and sync validator.
  form.registerField(
    "name",
    (s) => newSnapshots.push({ ...s }),
    { error: true, validationPending: true },
    { getValidator: () => () => undefined },
  );
  await flush();
  const fresh = form.getFieldState("name");
  assert.ok(fresh, "field re-registered");
  assert.equal(fresh.error, undefined);
  assert.equal(fresh.validationPending, false);

  // The old instance's Promise finally resolves with an error.
  dOld.resolve("OLD_INSTANCE_ERROR");
  await flush();

  assert.equal(form.getFieldState("name").error, undefined);
  assert.equal(form.getState().errors.name, undefined);
  assert.ok(newSnapshots.at(-1).error === undefined);
  assert.equal(form.getState().validationPending, false);
});

test("validationPending is exposed by getState/getFieldState and filtered subscriptions keep working", async () => {
  const d = deferred();
  const formErrorSnapshots = [];
  const fieldErrorSnapshots = [];
  const pendingSnapshots = [];

  const form = createForm({ onSubmit: noopSubmit, initialValues: { name: "" } });
  form.subscribe((s) => formErrorSnapshots.push(s), { errors: true });
  form.subscribe((s) => pendingSnapshots.push(s), { validationPending: true });
  form.registerField(
    "name",
    (s) => fieldErrorSnapshots.push(s),
    { error: true },
    {
      validateFields: [],
      getValidator: () => (value) => (value === "go" ? d.promise : undefined),
    },
  );
  await flush();

  const formErrorCalls = formErrorSnapshots.length;
  const fieldErrorCalls = fieldErrorSnapshots.length;
  assert.equal(form.getState().validationPending, false);
  assert.equal(form.getFieldState("name").validationPending, false);
  // useSyncExternalStore-style snapshot APIs expose the same flag.
  assert.equal(form.getFormSnapshot().validationPending, false);
  assert.equal(form.getFieldSnapshot("name").validationPending, false);

  form.change("name", "go");
  await flush();
  assert.equal(form.getState().validationPending, true);
  assert.equal(form.getFieldState("name").validationPending, true);
  assert.equal(form.getFormSnapshot().validationPending, true);
  assert.equal(form.getFieldSnapshot("name").validationPending, true);

  // subscribeFormState/subscribeFieldState route through the same filtered
  // subscription machinery and deliver the new boolean when subscribed.
  const formPendingViaApi = [];
  const unsubForm = form.subscribeFormState(
    (state) => formPendingViaApi.push(state.validationPending),
    { validationPending: true },
  );
  const fieldPendingViaApi = [];
  const unsubField = form.subscribeFieldState(
    "name",
    (state) => fieldPendingViaApi.push(state.validationPending),
    { validationPending: true },
  );
  assert.ok(formPendingViaApi.includes(true));
  assert.ok(fieldPendingViaApi.includes(true));

  // Only validationPending/validating moved; error subscriptions must be filtered out.
  assert.equal(formErrorSnapshots.length, formErrorCalls);
  assert.equal(fieldErrorSnapshots.length, fieldErrorCalls);
  assert.ok(pendingSnapshots.at(-1).validationPending === true);

  d.resolve("boom");
  await flush();

  assert.equal(form.getState().errors.name, "boom");
  assert.equal(form.getFieldState("name").error, "boom");
  assert.equal(formErrorSnapshots.at(-1).errors.name, "boom");
  assert.equal(fieldErrorSnapshots.at(-1).error, "boom");
  assert.equal(pendingSnapshots.at(-1).validationPending, false);
  assert.equal(form.getFormSnapshot().validationPending, false);
  assert.equal(form.getFieldSnapshot("name").validationPending, false);
  assert.ok(formPendingViaApi.at(-1) === false);
  assert.ok(fieldPendingViaApi.at(-1) === false);
  unsubForm();
  unsubField();
});

test("long form integration: username + inviteCode + password/confirm concurrent checks merge and submit the current values", async () => {
  const submitted = [];
  const dUserOld = deferred();
  const dUserNew = deferred();
  const dInvite = deferred();
  const dConfirmOld = deferred();
  const dConfirmNew = deferred();

  const form = createForm({
    onSubmit: (values) => submitted.push({ ...values }),
    initialValues: {
      username: "alice",
      inviteCode: "INVITE-0",
      password: "pw1",
      confirm: "pw1",
    },
  });

  form.registerField(
    "username",
    () => {},
    { value: true, error: true, validating: true, validationPending: true },
    {
      validateFields: [],
      getValidator: () => (value) => {
        if (value === "alice-old") return dUserOld.promise;
        if (value === "alice-new") return dUserNew.promise;
        return undefined;
      },
    },
  );
  form.registerField(
    "inviteCode",
    () => {},
    { error: true, validating: true, validationPending: true },
    {
      validateFields: [],
      getValidator: () => (value) => (value === "INVITE-X" ? dInvite.promise : undefined),
    },
  );
  form.registerField("password", () => {}, { value: true }, {
    validateFields: ["confirm"],
  });
  form.registerField(
    "confirm",
    () => {},
    { error: true, validating: true, validationPending: true, value: true },
    {
      validateFields: [],
      getValidator: () => (value, values) => {
        if (values.password === "pw1" && value === "match-old") return dConfirmOld.promise;
        if (values.password === "pw2") return dConfirmNew.promise;
        return value === values.password ? undefined : "confirm mismatch";
      },
    },
  );
  await flush();
  assert.equal(form.getState().validationPending, false);

  // 1) username old check starts and is later superseded by the new value.
  form.change("username", "alice-old");
  await flush();
  form.change("username", "alice-new");
  await flush();
  dUserNew.resolve(undefined);
  await flush();
  assert.equal(form.getFieldState("username").error, undefined);
  assert.equal(form.getFieldState("username").validationPending, false);
  assert.equal(form.getFieldState("username").validating, true); // old hung

  // 2) invite code check runs independently and still owns a valid job.
  form.change("inviteCode", "INVITE-X");
  await flush();
  assert.equal(form.getFieldState("inviteCode").validationPending, true);

  // 3) confirm is edited against pw1, then password change re-validates it.
  form.change("confirm", "match-old");
  await flush();
  form.change("password", "pw2");
  await flush();
  assert.equal(form.getFieldState("confirm").validationPending, true);
  assert.equal(form.getState().validationPending, true); // invite + new confirm

  // Both still-valid checks pass.
  dInvite.resolve(undefined);
  dConfirmNew.resolve(undefined);
  await flush();
  assert.equal(form.getFieldState("inviteCode").error, undefined);
  assert.equal(form.getFieldState("confirm").error, undefined);
  assert.equal(form.getFieldState("confirm").validationPending, false);
  // Only the two superseded (old username / old confirm) promises remain out.
  assert.equal(form.getState().validationPending, false);
  assert.equal(form.getState().validating, true);

  // Submit succeeds for the current values without waiting on stale promises.
  await form.submit();
  assert.deepEqual(submitted, [
    {
      username: "alice-new",
      inviteCode: "INVITE-X",
      password: "pw2",
      confirm: "match-old",
    },
  ]);

  // Stale late results must not alter the accepted current state.
  dUserOld.resolve("OLD_USERNAME_ERROR");
  dConfirmOld.resolve("OLD_CONFIRM_ERROR");
  await flush();
  assert.equal(form.getFieldState("username").error, undefined);
  assert.equal(form.getFieldState("confirm").error, undefined);
  assert.deepEqual(form.getState().errors, {});
  assert.equal(form.getState().validating, false);
  assert.equal(submitted.length, 1);

  console.log(
    "OBS long-form concurrency: dependency revalidation + independent fields + stale-promise submit all merged correctly",
  );
});
