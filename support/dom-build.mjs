import {cp,mkdir,writeFile,readFile,rm} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
export async function build(){
 const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
 const out=path.join(root,'.dom-modules');await rm(out,{recursive:true,force:true});await mkdir(out);
 for(const dir of ['src','plugins'])await cp(path.join(root,dir),path.join(out,dir),{recursive:true});
 await mkdir(path.join(out,'support'));await cp(path.join(root,'support/baseline.browser.js'),path.join(out,'support/baseline.browser.js'));
 await writeFile(path.join(out,'package.json'),'{"type":"module"}');
 const core=path.join(out,'src/Sortable.js');const pkg=JSON.parse(await readFile(path.join(root,'package.json'),'utf8'));
 await writeFile(core,(await readFile(core,'utf8')).replace("import { version } from '../package.json';",`const version = ${JSON.stringify(pkg.version)};`));
 return out;
}
