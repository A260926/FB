import {Window} from '../tests/runtime/node_modules/happy-dom/lib/index.js';
import {readFileSync} from 'node:fs';
export function world(){
 const window=new Window({url:'http://note.invalid/',settings:{enableJavaScriptEvaluation:true,suppressInsecureJavaScriptEnvironmentWarning:true}});
 window.eval(readFileSync(new URL('../vendor/squire/dist/squire-raw.js',import.meta.url),'utf8'));
 const document=window.document,host=document.createElement('main');document.body.append(host);
 return {window,document,host,async close(){await window.happyDOM.abort();window.close();}};
}
export const settle=async()=>{await new Promise(r=>setTimeout(r,0));await new Promise(r=>setTimeout(r,0));};
export function select(window,a,ao,b,bo){window.getSelection().setBaseAndExtent(a,ao,b,bo);}
