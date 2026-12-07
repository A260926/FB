import {Window} from '../tests/runtime/node_modules/happy-dom/lib/index.js';import {readFileSync} from 'node:fs';
export function world(){
 const window=new Window({url:'http://composer.invalid/',settings:{enableJavaScriptEvaluation:true,suppressInsecureJavaScriptEnvironmentWarning:true}}),document=window.document;
 // Happy DOM has no legacy execCommand. Only non-mutating Pell configuration is permitted here.
 document.execCommand=(command)=>{if(command==='defaultParagraphSeparator')return true;throw Error('unsupported browser-only execCommand: '+command);};
 document.queryCommandState=()=>false;document.queryCommandValue=()=>'div';
 window.eval(readFileSync(new URL('../vendor/pell/dist/pell.js',import.meta.url),'utf8'));
 const host=document.createElement('main');document.body.append(host);
 return {window,document,host,async close(){await window.happyDOM.abort();window.close();}};
}
export const settle=async()=>{await new Promise(r=>setTimeout(r,0));await new Promise(r=>setTimeout(r,0));};
export function caret(w,node,offset){w.getSelection().setBaseAndExtent(node,offset,node,offset);w.document.dispatchEvent(new w.Event('selectionchange'));}
export function input(w,root,{data='',inputType='insertText',isComposing=false}={}){root.dispatchEvent(new w.InputEvent('input',{bubbles:true,data,inputType,isComposing}));}
