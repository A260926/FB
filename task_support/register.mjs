import { registerHooks } from 'node:module';
import fs from 'node:fs';
registerHooks({load(url,context,nextLoad){
 if(url.endsWith('.glsl'))return {format:'module',source:'export default '+JSON.stringify(fs.readFileSync(new URL(url),'utf8'))+';',shortCircuit:true};
 return nextLoad(url,context);
}});
