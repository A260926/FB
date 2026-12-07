import {createRequire} from 'node:module';
import {fileURLToPath} from 'node:url';
const require=createRequire(import.meta.url);
for(const [name,version] of [['acorn','6.4.2'],['acorn-walk','6.2.0'],['acorn-loose','6.1.0']]){
 const p=require('../vendor/runtime_modules/'+name+'/package.json');
 if(p.version!==version)throw new Error('Bundled dependency version mismatch: '+name);
}
console.log('OFFLINE_RUNTIME_OK');
