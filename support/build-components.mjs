import {build} from 'esbuild';
import {readFile} from 'node:fs/promises';
const pkg=JSON.parse(await readFile('package.json','utf8'));
await build({entryPoints:['src/shoelace.ts'],bundle:true,format:'esm',platform:'browser',target:'es2020',outfile:'dist/shoelace.js',define:{'process.env.NODE_ENV':'"production"','__SHOELACE_VERSION__':JSON.stringify(pkg.version.toString())}});
