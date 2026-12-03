import { build } from 'esbuild';
import { umdWrapper } from 'esbuild-plugin-umd-wrapper';

await build({
  entryPoints: ['tools/umd-entry.ts'],
  bundle: true,
  format: 'umd',
  plugins: [umdWrapper({ libraryName: 'SignaturePad' })],
  target: 'es2020',
  legalComments: 'inline',
  banner: {
    js: `/*!
 * Signature Pad v5.1.8 | https://github.com/szimek/signature_pad
 * (c) 2026 Szymon Nowak | Released under the MIT license
 */`,
  },
  outfile: 'docs/js/signature_pad.umd.min.js',
  minify: true,
});
console.log('BUILD_OK');
