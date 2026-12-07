# Table layout workspace

Run `node --test tests/*.test.cjs` from this directory. Node.js 20+ is required.
The original TanStack table-core TypeScript is transpiled in memory by the bundled
Sucrase 3.35.1 package; no install or download is performed at runtime.
`fixtures/table.cjs` constructs a controlled table with a split group header.
This seed contains existing table behavior, fixtures and baseline tests only.

Upstream: https://github.com/TanStack/table
Commit: f4dc742b7b8bf01bb7dd10ee7d2f238400befcc0 (v8.21.3), MIT.
All files under packages/table-core/src start from the upstream files, with
the additions below.
Vendor dependencies and their licenses are retained in vendor/node_modules;
versions, tarball locations and integrity values are recorded in vendor/package-lock.json.

## Additions

### Whole-group column resizing

`columnResizeGroupMode: true` (table option, default `false`) makes dragging
the resize handle of any segment of a (possibly pinning-split) group header
resize the whole group. The participant set is fixed at gesture start: every
visible, resizable leaf column of the group, counted once, including leaves
in the left and right pinning areas. Hidden and `enableResizing: false`
columns never move. The drag delta is distributed proportionally to each
participant's width at gesture start; columns reaching `minSize`/`maxSize`
hand their remaining share to columns that still have room, and the gesture
stops at the reachable total when every column is saturated. Only clamped,
in-limit values are written to `columnSizing`. The same rules apply to mouse
and touch gestures, LTR and RTL directions, and the `onChange`/`onEnd`
resize modes. With the option off (or for plain leaf headers), the upstream
per-leaf behavior is unchanged.

### Layout snapshots

- `table.captureLayout()` returns a plain, serializable
  `{version: 1, columnOrder, columnPinning, columnVisibility, columnSizing}`
  snapshot keyed by stable leaf column ids. In-progress `columnSizingInfo`
  is never included, so only committed sizes are captured.
- `table.restoreLayout(snapshot)` applies the snapshot after validating it:
  deleted columns are ignored, new columns append in current definition
  order, missing properties keep the current configuration, and widths are
  clamped to the current `minSize`/`maxSize`. Unknown versions, duplicate
  order ids, non-finite widths and an id pinned on both sides throw before
  any state change. A controlled table receives exactly one
  `onStateChange` carrying the full layout. Restoring cancels any
  in-progress resize gesture so its stale events cannot overwrite the
  restored layout.

