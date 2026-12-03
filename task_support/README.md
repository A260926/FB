Run `npm ci --prefix task_support`, then `node task_support/run.cjs baseline`.
The runner only checks existing production behavior. Target mode loads the new test entry requested by the user and fails if it is absent.
The original upstream source and tests are kept unchanged. jsdom supplies a DOM, not a browser layout engine.
