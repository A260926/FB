# This documentation is meant to be read on [final-form.org](https://final-form.org/docs/final-form/types/EditSession). Links may not work on Github.com.

# `EditSession`

Returned by [`FormApi.beginEdit()`](FormApi#beginedit). An isolated, tentative
editing session backed by its own [`FormApi`](FormApi).

## `form`

```ts
FormApi
```

A fully functional form seeded with the main form's values when the session
opened. Use its field bindings, subscriptions and validation exactly like the
main form. Only the paths passed to `beginEdit()` can be changed; every other
value is read-only so cross-field validation keeps working. Nothing done on
this form reaches the main form until [`commit()`](#commit) succeeds.

## `commit`

```ts
() => Promise<EditSessionCommitResult>
```

Validates the latest candidate values — the main form's current values with the
session's actually edited paths overlaid — using the main form's record-level
and registered field-level rules, then writes them back atomically.

Resolves to one of:

- `{ status: 'committed', values }`
- `{ status: 'invalid', errors }`
- `{ status: 'conflict', conflicts }`
- `{ status: 'cancelled' }`

If validation is asynchronous, it always waits on the newest candidate: edits
made while waiting, or main-form changes landing while waiting, cause conflicts
to be re-checked and validation to re-run rather than letting a stale result
pass. After `invalid` or `conflict` the session stays open and can be edited or
cancelled; after `committed` or `cancelled` it is closed.

## `cancel`

```ts
() => void
```

Discards every tentative edit and closes the session immediately. A commit
already in flight resolves with `status: 'cancelled'`, and validation results
that arrive afterwards can never reach the main form or a later session.
