import {createRequire} from 'node:module';
import {readdir,readFile,mkdir,writeFile} from 'node:fs/promises';
import {resolve} from 'node:path';
const require=createRequire(import.meta.url);
const {transform}=require('../vendor/sucrase/dist/index.js');
const src=resolve('src'),out=resolve('.generated');
await mkdir(out,{recursive:true});
for(const file of await readdir(src)){
 if(!file.endsWith('.js'))continue;
 let code=await readFile(resolve(src,file),'utf8');
 code=code.replaceAll('process.env.COMPONENT_LIBRARY',JSON.stringify('PREACT'));
 code=transform(code,{transforms:['jsx'],jsxPragma:'createElement',production:true,filePath:file}).code;
 code=code.replace(/(from\s+['"])(\.\/[^'"]+)(['"])/g,(_m,a,b,c)=>a+b+(b.endsWith('.js')?'':'.js')+c);
 await writeFile(resolve(out,file),code);
}
