# task_support

Run `bash task_support/run.sh baseline` to execute the existing Go tests and a
small capability probe. The original ordinary for-if behavior uses raw candidate
counts; a macro can already render a finite tree. The probe reports that
native recursive-for syntax and loop-value calls were initially unavailable.
The probe is a command, so it is not executed by the future target test mode.

The recursive-loop extension is implemented in the `stick` package
(`recursive.go`, plus parser/executor hooks) and exercised by
`recursive_target_test.go` (package `tasksupport`). Run
`bash task_support/run.sh target` to run the complete repository suite with the
race detector; it requires the three groups below to complete normally with at
least one recorded `taskcheck` check each and rejects skipped groups.

## Recursive loops

A `for` loop may carry a trailing `recursive` modifier that belongs to that
loop only:

```twig
{% for node in nodes recursive %}
  <li>{{ node.name }}
    {% if node.children %}<ul>{{ loop(node.children) }}</ul>{% endif %}
  </li>
{% endfor %}

{% for key, node in nodes if visible(node) recursive %}
  ...
{% endfor %}
```

Semantics:

- The optional `if` condition is evaluated once per raw candidate in the
  existing `Iterate` order, before the new layer's `loop` is bound. It can read
  the candidate key/value and the enclosing (call-site) variables; without an
  `if` every candidate is retained.
- The body and all `loop` properties
  (`index`, `index0`, `first`, `last`, `length`, `revindex`, `revindex0`)
  describe the **retained** sibling sequence. Original iteration keys are
  preserved as the loop's key variable.
- When every candidate is filtered out, or the input is `nil`/empty, the
  loop's `{% else %}` body runs exactly once.
- Ordinary `for` and ordinary `for ... if` keep their historical behavior
  (the `if` is a body `IfNode`; `loop.length` counts raw candidates and an
  all-filtered non-empty input does not trigger `else`).

The `loop` value is a callable frame in addition to carrying metadata:

- `loop(children)` renders the same loop body over the given collection and
  returns the rendered fragment string. The call takes exactly one collection
  argument; argument evaluation and body errors propagate as normal execution
  errors.
- Root level `depth`/`depth0` are `1`/`0`; each sub-call increments them.
  A child frame's `parent` is the loop value of the recursive iteration that
  initiated the call. At the root, `loop.parent` keeps the meaning of the
  enclosing outer loop's `loop`.
- A frame can be saved with `{% set branch = loop %}` and later invoked from
  an inner ordinary `for` (or anywhere the alias is in scope):
  `branch(children)` still calls the original recursive loop, and the child
  level's `depth`/`parent` follow the aliased iteration. A global function
  with the same name cannot shadow the bound alias.
- A sub-call reads the call-site bindings, but its loop variables, `loop`
  and `{% set %}` assignments are confined to the call (a scope write barrier
  plus per-iteration scopes); the caller's node, ordinary/recursive loop
  metadata and variables are restored on return. Application objects are not
  deep-copied.
- Each sub-call re-filters its own collection; no visible children or loop
  frames are written back to the shared AST. Per-`Execute` state (and a fresh
  parsed tree per `Env.Execute`) makes concurrent Executes of one `Env`
  independent; the test suite runs under `-race`.

### Auto-escaping

With `twig.NewAutoEscapeExtension()` on an HTML template (name ending in
`.html.twig`, or any default-HTML template), every `{{ ... }}` print is wrapped
with the project's `escape` filter. The fragment returned by `loop(...)` is
the output of walking the shared body, so each interpolated user value has
already been escaped exactly once; the fragment is then returned as an
HTML-safe value so the enclosing print's escape pass does not double-escape
it. Static template markup in the body is rendered normally. This does not
disable escaping or mark raw node text safe.

## Target test groups

`recursive_target_test.go` contains, all wrapped with
`taskcheck.Run(t, func(c *taskcheck.C) { ... })` and asserting through
`c.Check`:

- `TestRecursiveFilteredSequence` — parser/AST shape, side-effectful filter
  call counts and order, retained-sequence metadata/keys/depth, filtered-empty
  and nil/empty `else`, and unchanged ordinary for/for-if behavior.
- `TestRecursiveLoopFrames` — four-level branches, `depth`/`depth0` and
  `parent` linkage to the initiating iteration, `{% set branch = loop %}`
  alias invoked from an inner ordinary `for` against a same-named global
  decoy, post-call variable/frame restoration, per-call empty filtering and
  hidden-branch pruning.
- `TestRecursiveRendering` — HTML special characters escaped exactly once with
  nested template markup preserved, sub-call arity/body errors followed by
  successful re-render on the same `Env`, and concurrent shared/divergent
  Executes of one `Env` (race detector).

The Go dependency is included in `vendor`, including its license. Both modes
use `-mod=vendor`, `GOPROXY=off`, `GOSUMDB=off`, and `GOTOOLCHAIN=local`.
Only a local Go toolchain and Bash are required; no module installation step is
necessary. Build artifacts use a temporary-directory cache.
