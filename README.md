# Table layout workspace

Run `node --test tests/*.test.cjs` from this directory. Node.js 20+ is required.
The original TanStack table-core TypeScript is transpiled in memory by the bundled
Sucrase 3.35.1 package; no install or download is performed at runtime.
`fixtures/table.cjs` constructs a controlled table with a split group header.
This seed contains existing table behavior, fixtures and baseline tests only.

Upstream: https://github.com/TanStack/table
Commit: f4dc742b7b8bf01bb7dd10ee7d2f238400befcc0 (v8.21.3), MIT.
All files under packages/table-core/src are unchanged upstream files.
Vendor dependencies and their licenses are retained in vendor/node_modules;
versions, tarball locations and integrity values are recorded in vendor/package-lock.json.
