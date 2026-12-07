import {build} from 'esbuild-wasm';
import {readFile} from 'node:fs/promises';
import path from 'node:path';
const root=process.cwd();
const aliases={};
for(const pkg of ['core','timegrid','daygrid','interaction','luxon3']){
  aliases[`@fullcalendar/${pkg}`]=path.join(root,`packages/${pkg}/src/index.ts`);
  aliases[`@fullcalendar/${pkg}/internal`]=path.join(root,`packages/${pkg}/src/internal.ts`);
}
aliases['@fullcalendar/core/preact']=path.join(root,'packages/core/src/preact.ts');
const config={entryPoints:['scripts/entry.ts'],bundle:true,platform:'browser',target:'es2020',logLevel:'error',tsconfigRaw:{compilerOptions:{useDefineForClassFields:false}},alias:aliases,jsxFactory:'createElement',jsxFragment:'Fragment',plugins:[{name:'upstream-css-comments',setup(b){b.onLoad({filter:/\.css$/},async ({path:p})=>({contents:(await readFile(p,'utf8')).replace(/(^|\n)([ \t]*)\/\/[^\n]*/g,'$1$2').replace(/[ \t]+\/\/[^\n]*/g,''),loader:'css'}));}},{name:'upstream-package-templates',setup(b){b.onLoad({filter:/packages\/.*\.(ts|tsx)$/},async ({path:p})=>{
 const pkg=p.match(/packages\/([^/]+)\/src/)[1];
 const contents=(await readFile(p,'utf8')).replaceAll('<%= pkgName %>',`@fullcalendar/${pkg}`).replaceAll('<%= pkgVersion %>','6.1.19');
 return {contents,loader:p.endsWith('.tsx')?'tsx':'ts'};
});}}]};
await build({...config,format:'cjs',outfile:'.runtime/calendar.cjs'});
await build({...config,format:'iife',globalName:'CalendarSeed',outfile:'.runtime/calendar.js'});
console.log('BUILD_OK source-bundle');
