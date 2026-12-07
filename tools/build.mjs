import {mkdir,readFile,writeFile,rm} from 'node:fs/promises';
await rm('build',{recursive:true,force:true});await mkdir('build');
const js=await readFile('node_modules/prosemirror-transform/dist/index.js','utf8');if(!js.includes('class Transform'))throw Error('missing production distribution');await writeFile('build/index.js',js);console.log('BUILD_OK fixed npm production distribution');
