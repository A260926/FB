import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
for(const name of fs.readdirSync(path.join(root,'vendor/npm'))){
 fs.cpSync(path.join(root,'vendor/npm',name),path.join(root,'node_modules',name),{recursive:true});
}
console.log('LOCAL_DEPENDENCIES_READY');
