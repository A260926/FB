import { build } from 'esbuild';
await build({
  entryPoints: ['src/router.ts'], bundle: true, format: 'esm', platform: 'browser',
  target: 'es2022', outfile: '.seed-check/router.bundle.mjs',
  nodePaths: ['.seed-check/node_modules'],
  inject: ['scripts/register.js'],
  define: { __NAME__: '"@vaadin/router"', __VERSION__: '"2.0.1"' }
});
console.log('UPSTREAM_ROUTER_BUILD_OK');
