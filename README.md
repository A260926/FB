This is an offline source subset of Hopding/pdf-lib 1.17.1, commit
93dd36e85aa659a3bca09867d2d8fac172501fbe (MIT).
All 139 files under src/ are unchanged upstream production source. See
SOURCE_MANIFEST.json for Git blob identities and dependency provenance.

Run the existing-behavior baseline from this directory with Node.js 26:

    node task_support/baseline.cjs

No install command or network request is needed. task_support/load-source.cjs
resolves upstream src/ aliases and transpiles TypeScript to CommonJS in memory
using a fixed vendored compiler. It never executes an old compiled copy of
pdf-lib. Runtime packages pako, @pdf-lib/standard-fonts, and @pdf-lib/upng are
included with their licenses under task_support/deps/; they are original
published dependency distributions, not generated output.

A JavaScript regression can require task_support/load-source.cjs and use the
returned public APIs. Source edits are used on the next process invocation.
The baseline only checks existing shared widgets, document save/load/edit,
and the existing whole-form flatten path. It does not provide selective
flattening, target tests, a browser preview, or a rendering oracle. Write new
example PDFs and other generated files under output/ rather than committing
them as input.
