// Offline build support only; does not implement stacked segment layout.
const path = require('node:path');
const esbuild = require('../vendor/esbuild-wasm/lib/main.js');
process.chdir(path.join(__dirname, '..'));
(async () => {
  await esbuild.build({entryPoints:['src/main.js'],bundle:true,platform:'browser',format:'iife',globalName:'PeaksModule',footer:{js:'var Peaks = PeaksModule.default;'},outfile:'demo/peaks.js',nodePaths:[path.resolve('vendor')],logLevel:'warning'});
  await esbuild.build({entryPoints:['support-tools/baseline-entry.mjs'],bundle:true,platform:'browser',format:'cjs',outfile:'.baseline-support/production.cjs',nodePaths:[path.resolve('vendor')],logLevel:'warning'});
  console.log('OFFLINE_BUILD_OK source=src/main.js');esbuild.stop();
})().catch(e => {console.error(e);esbuild.stop();process.exitCode=1;});
