import {cpSync,mkdirSync,rmSync,writeFileSync,symlinkSync} from 'node:fs';
import {spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
process.chdir(fileURLToPath(new URL('..',import.meta.url)));
mkdirSync('node_modules',{recursive:true});
for(const n of ['typescript','orderedmap','prosemirror-model','prosemirror-transform','prosemirror-view']) {
 rmSync(`node_modules/${n}`,{recursive:true,force:true});
 cpSync(`vendor/runtime_modules/${n}`,`node_modules/${n}`,{recursive:true});
}
rmSync('dist',{recursive:true,force:true});
const p=spawnSync(process.execPath,['node_modules/typescript/lib/tsc.js','src/index.ts','task_support/vendor-types.d.ts','--target','es2020','--module','commonjs','--moduleResolution','node','--strict','--declaration','--skipLibCheck','--outDir','dist'],{stdio:'inherit'});
if(p.status!==0)process.exit(p.status||1);
writeFileSync('dist/package.json','{"type":"commonjs"}\n');
writeFileSync('dist/index.cjs',"module.exports = require('./index.js');\n");
rmSync('node_modules/prosemirror-state',{recursive:true,force:true});
symlinkSync('..','node_modules/prosemirror-state');
console.log('OFFLINE_BUILD_OK');
