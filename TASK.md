# Catalog GraphQL service + batch field resolution

The root module is `graphql-go/graphql`; upstream library source stays
API-compatible. `app/catalog` is a small HTTP application with a JSON
fixture, a schema, a bulk-capable store and ordinary per-card field
resolution (kept as the reference path).

Run `bash task_support/run.sh baseline` to exercise the ordinary
(per-card) path only. Run `bash task_support/run.sh target` to run the
batch tests under `-race`, the fixed `cmd/batch-consumer` probe, and the
`examples/batch-catalog` demo, which writes `out/batch.json`.

## New API

```go
type BatchResult struct { Value interface{}; Error error }
type BatchResolveFn func([]ResolveParams) ([]BatchResult, error)
```

`Field` and `FieldDefinition` both gained `BatchResolve`. A field with
`BatchResolve` uses the layered batch executor; otherwise `Resolve` and
`DefaultResolveFn` behave exactly as before. `Do`, `Execute`,
`ExecutePlan`, queries and mutations all support it. Subscriptions are
unchanged.

Batch results map to inputs by position. `Value` accepts the same value,
object, list and `func() (interface{}, error)` thunk forms as an ordinary
resolver. A per-item `Error` fails only that occurrence; an error returned
as the batch function's second result fails every input; a result-length
mismatch fails the group with a `batch result count mismatch` message.
Errors are located at the original response alias / list index, and
normal NonNull/List propagation applies, so a leaf error can null a list,
a parent object or the whole `data` payload.

## Layering rules

- Layer 1 is the root selection. A field returning an object or a list of
  objects puts its child selection into the next layer; list indices do
  not add a layer.
- A layer's occurrences are collected first (parents in response-tree
  order, fields in merged document order, list indices in order), then
  grouped by concrete `*FieldDefinition` identity. Same-named fields on
  different types are separate groups; aliases are not deduplicated;
  merged fragments contribute one occurrence; skipped fields contribute
  none.
- Every group runs once with its occurrences in appearance order. Each
  occurrence keeps its own `Source`, coerced `Args`, `Context`,
  `Info.Path` and `FieldASTs`.
- Ordinary resolvers (and their thunks) that return parent objects add
  those parents to the same next layer. No next-layer work begins until
  every group in the current layer has settled. Thunks are materialized
  inside the layer; there is no timer-based waiting and no cross-request
  batching. All per-request state lives outside the reusable `Plan`.
- Mutations treat root fields as barriers: the previous root field and its
  entire subtree (children, thunks and batches) settle before the next
  root resolver is called; batches never span root fields.
- Nulled subtrees launch no further work. A sibling occurrence in the same
  batch still receives its own result.

## Files

- `batch_executor.go` — layered executor implementation.
- `batch_resolve_test.go` — `TestBatchWaves`, `TestBatchNulls`,
  `TestBatchIsolation` (TaskCheck groups).
- `examples/batch-catalog/main.go` — runnable demo: one batched call for
  aliased card lists, leaf-error null propagation, and serial mutation
  roots.
- `cmd/batch-consumer` — fixed application consumer that rebuilds
  `out/batch.json`.
