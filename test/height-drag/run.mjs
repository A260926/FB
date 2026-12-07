#!/usr/bin/env node
// Runs the height-drag checks:
//   - animate-height-drag.test.mjs exercises the real component
//   - docs-sidebar.test.mjs exercises the docs sidebar example
// Both are bundled with esbuild (the component and the docs example are TSX)
// and then executed in node against a jsdom-based DOM environment.
//
// Browser-paint checks live in cypress/e2e/height-drag.cy.js and can be run
// separately with `npm run test:height-drag:browser`.

import { build } from 'esbuild';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, resolve } from 'node:path';
import { mkdirSync } from 'node:fs';

const here = dirname(fileURLToPath(import.meta.url));
const buildDirectory = resolve(here, '.build');
mkdirSync(buildDirectory, { recursive: true });

const requestedEntry = process.argv[2];

const suites = requestedEntry
  ? [{ name: 'requested', entry: resolve(requestedEntry) }]
  : [
      { name: 'component', entry: resolve(here, 'animate-height-drag.test.mjs') },
      { name: 'docs-sidebar', entry: resolve(here, 'docs-sidebar.test.mjs') },
      { name: 'legacy-parity', entry: resolve(here, 'legacy-parity.test.mjs') },
    ];

let failed = 0;

for (const suite of suites) {
  const outfile = resolve(buildDirectory, `${suite.name}.test.mjs`);

  await build({
    entryPoints: [suite.entry],
    outfile,
    bundle: true,
    format: 'esm',
    platform: 'node',
    target: 'node20',
    packages: 'external',
    sourcemap: 'inline',
    jsx: 'transform',
    logLevel: 'warning',
  });

  // eslint-disable-next-line no-console
  console.log(`\n# ${suite.name}`);

  const result = spawnSync(process.execPath, [outfile], {
    stdio: 'inherit',
    env: process.env,
  });

  if (result.status !== 0) {
    failed += 1;
  }
}

process.exit(failed > 0 ? 1 : 0);
