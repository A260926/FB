import {mkdir,cp,readFile} from 'node:fs/promises';
const packages=JSON.parse(await readFile('vendor/ORIGINS.json','utf8'));
await mkdir('node_modules',{recursive:true});
for(const p of packages)await cp('vendor/'+p.name,'node_modules/'+p.name,{recursive:true});
console.log('LOCAL_DEPENDENCIES_READY');
