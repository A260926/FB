import fs from 'node:fs';
const target=new URL('../node_modules',import.meta.url);
if(fs.existsSync(target)){if(!fs.lstatSync(target).isSymbolicLink()||fs.readlinkSync(target)!=='vendor/runtime_modules')throw Error('unexpected node_modules path');}
else fs.symlinkSync('vendor/runtime_modules',target,'dir');
console.log('LOCAL_DEPENDENCIES_READY');
