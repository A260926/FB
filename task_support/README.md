The baseline invokes the unmodified Hono application against a temporary Git repository.
It checks diff contents, full-file retrieval, comment/reply/status round trips, stale blob rejection and deletion.
It does not implement or verify comment relocation.

Install the pinned upstream dependency graph with `pnpm install --frozen-lockfile --ignore-scripts`.
Run `pnpm run build && pnpm exec tsx task_support/baseline.ts` for the existing behavior.
The future target command is `pnpm run build && node task_support/target.mjs`.
It requires the new integration file and at least four passing Node test cases; missing, empty, failed or skipped suites fail.
