import fs from 'node:fs';
import path from 'node:path';
const root=path.resolve(import.meta.dirname,'..');
const manifest=JSON.parse(fs.readFileSync(path.join(root,'vendor/manifest.json'),'utf8'));
if(manifest.format!==1)throw Error('Unsupported vendor manifest');
fs.mkdirSync(path.join(root,'node_modules'),{recursive:true});
for(const item of manifest.packages){
 if(!/^[a-z][a-z0-9-]*$/.test(item.name))throw Error('Invalid package name');
 const source=path.resolve(root,item.path);
 if(!source.startsWith(path.join(root,'vendor/packages')+path.sep))throw Error('Vendor path escapes packages');
 const p=JSON.parse(fs.readFileSync(path.join(source,'package.json'),'utf8'));
 if(p.name!==item.name||p.version!==item.version)throw Error('Vendor version mismatch: '+item.name);
 if(!fs.existsSync(path.join(source,'LICENSE')))throw Error('Missing package license');
 fs.cpSync(source,path.join(root,'node_modules',item.name),{recursive:true,force:true});
}
console.log('LOCAL_VENDOR_READY '+manifest.packages.length);
