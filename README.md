# Golden Layout

[![NPM version](https://img.shields.io/npm/v/golden-layout)](https://www.npmjs.com/package/golden-layout) [![License](https://img.shields.io/github/license/golden-layout/golden-layout)](https://img.shields.io/github/license/golden-layout/golden-layout)

Golden Layout is a Javascript layout manager which enables you to layout components in a web page and re-arrange them with drag and drop. Its features include:

* Native popup windows
* Touch support
* Support for application frameworks such as Angular and Vue
* Virtual components
* Comprehensive API
* Load and save layouts
* Focus components
* Completely themeable
* Works in modern browsers (Firefox, Chrome)
* Responsive design

## Pixel size constraints

Components can report pixel-level `minWidth / maxWidth / minHeight / maxHeight`
constraints from their `ComponentContainer`:

```ts
container.reportSizeConstraints({ minWidth: 320, maxWidth: 360, minHeight: 300 });
// omitted minimums default to 0; omitted maximums default to Number.POSITIVE_INFINITY
```

A report is validated atomically — an illegal interval (negative/non-numeric
values or `min > max`) throws an `ApiError`, the whole report is rejected and
the previous constraints stay in force; other panels are unaffected. Stacks
forward only the **active tab's** constraints (tab switches update immediately),
and nested rows/columns combine constraints on both axes while accounting for
real header and splitter occupancy. During a splitter drag, a tab switch or a
new report recomputes the feasible range from the current gesture position and
clamps it (no jump back to the drag-start ratio, no negative sizes). When the
viewport cannot satisfy all minimums, the affected row/column enters a scrollable
overflow layout that preserves minimums; when space returns, the last feasible
ratios are restored and temporary overflow sizes are never saved by
`saveLayout()`.

* Interactive nested example: [`examples/constraints-demo/`](examples/constraints-demo/README.md)
  — `npm run demo:constraints`
* Browser-level coverage (real DOM sizes, pointer drags, save/reload ratios,
  consecutive tab convergence): `test/specs/size-constraints-tests.ts`

## Development

Except for simple bug-fixes, commits should go into the `dev` branch, which will become version 3.0.  The `dev` branch is quite unstable (and not backwards compatible), but should hopefully stabilize soon.

## Installation
See the instructions [here](docs/index.md#installation--usage).

## More information

For more information, please refer to the [Golden Layout website](https://golden-layout.github.io/golden-layout)
