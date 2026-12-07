import { build } from 'esbuild';
await build({
  entryPoints: ['src/index.ts'], bundle: true, format: 'esm', platform: 'browser',
  target: 'es2022', outfile: '.seed-check/swup.bundle.mjs'
});
console.log('UPSTREAM_SWUP_BUILD_OK');
