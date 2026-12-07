import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {stripTypeScriptTypes} from 'node:module';
const sourceURL = (path, imports = {}) => {
  let source = readFileSync(path,'utf8').replace(/import\s*\{[^}]*\}\s*from\s*['"]\.\/types['"];?/g,'');
  for (const [name,url] of Object.entries(imports)) source=source.replaceAll(`'${name}'`,`'${url}'`);
  return 'data:text/javascript;base64,'+Buffer.from(stripTypeScriptTypes(source,{mode:'strip'})).toString('base64');
};
class Target extends EventTarget {
  constructor(tagName='BUTTON') {super();this.tagName=tagName;this.isContentEditable=false;this.readOnly=false;this.type='text';}
}
globalThis.document=new Target('#document');
globalThis.window=new Target('WINDOW');
const utils=sourceURL('src/utils.ts');
const vars=sourceURL('src/var.ts',{'./utils':utils});
const entry=sourceURL('src/index.ts',{'./utils':utils,'./var':vars});
const {default:hotkeys}=await import(entry);
const press=(key,code,keyCode,target=document)=>{
  for(const type of ['keydown','keyup']) {
    const e=new Event(type,{cancelable:true});
    Object.assign(e,{key,code,keyCode,which:keyCode,ctrlKey:false,altKey:false,shiftKey:false,metaKey:false});
    target.dispatchEvent(e);
  }
};
const calls=[];
hotkeys('a','editor',()=>calls.push('editor'));
hotkeys('a',()=>calls.push('global'));
hotkeys('a','other',()=>calls.push('other'));
hotkeys.setScope('editor');press('a','KeyA',65);
assert.deepEqual(calls,['editor','global']);
const wildcard=[];
hotkeys('*',{keyup:true},e=>wildcard.push(e.type));
press('q','KeyQ',81);
assert.deepEqual(wildcard,['keydown','keyup']);
hotkeys.unbind('*','all');
const element=new Target();const local=[];
hotkeys('b',{element},()=>local.push('local'));
press('b','KeyB',66,element);
assert.deepEqual(local,['local']);
const input=new Target('INPUT');let blocked=0;
hotkeys('a',{element:input},()=>blocked++);
press('a','KeyA',65,input);assert.equal(blocked,0);
input.readOnly=true;press('a','KeyA',65,input);assert.equal(blocked,1);
hotkeys.deleteScope('editor');assert.equal(hotkeys.getScope(),'all');
press('a','KeyA',65);assert.deepEqual(calls,['editor','global','global']);
assert.deepEqual(hotkeys.getPressedKeyCodes(),[]);
const listed=hotkeys.getAllKeyCodes().map(({scope,shortcut})=>({scope,shortcut}));
assert.equal(listed.some(x=>x.scope==='editor'),false);
hotkeys.unbind();assert.deepEqual(hotkeys.getAllKeyCodes(),[]);
console.log(JSON.stringify({node:process.version,scopeCalls:calls,wildcard,local,inputCalls:blocked,listed,status:'HOTKEYS_BASELINE_OK'},null,2));
console.log('HOTKEYS_BASELINE_OK');
