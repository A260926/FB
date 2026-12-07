Run from the repository root with Node.js >=24:

    node baseline-support/build.cjs && node --test baseline-support/core.test.cjs

The offline build uses the included unmodified TypeScript 5.7.3 compiler
(Apache-2.0, with LICENSE and third-party notices). No npm install is needed.
It transpiles current src/*.ts to support-build/cjs for Node and support-build/esm
for direct browser imports. The ESM build only appends .js to local imports.
Existing upstream dist CSS can be used for baseline browser demos.

The tests execute production traversal, node creation, row virtualization,
scrollTo, column widths and the existing external breadcrumb. The fixture stops
browser initialization and records row markup in memory. These tests do not
exercise full browser rendering or any requested new functionality.

This build is transpilation, not a semantic TypeScript type check. The upstream
Rollup/Sass/QUnit development toolchain is not installed by this scaffold.
