import {writeFile,readFile,mkdir,rename} from 'node:fs/promises';
import {join} from 'node:path';
export async function saveText(dir,text) {await mkdir(dir,{recursive:true});const file=join(dir,'plan.todo');await writeFile(file+'.tmp',text);await rename(file+'.tmp',file);return {bytes:Buffer.byteLength(text)};}
export async function readSaved(dir) {return readFile(join(dir,'plan.todo'),'utf8');}
