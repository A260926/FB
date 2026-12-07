import {createRequire} from 'node:module';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import Module from 'node:module';
import {setupDOM} from './dom.mjs';
export async function load(){
 const env=setupDOM();
 const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
 process.env.NODE_PATH=path.join(root,'vendor');Module._initPaths();
 const require=createRequire(import.meta.url);
 const Flickity=require('../js/index.js');
 return {...env,Flickity,root};
}
