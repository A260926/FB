import {readFile} from 'node:fs/promises';
export default class FileBackend {
 type='backend';callbackApi=true;
 constructor(base=new URL('../fixtures/locales/',import.meta.url)){this.base=base;this.reads=[];this.gates=new Map();this.started=new Map();}
 hold(lng,ns){const key=lng+'|'+ns;let release;const promise=new Promise(r=>release=r);this.gates.set(key,promise);return ()=>{this.gates.delete(key);release();};}
 waitFor(lng,ns){const key=lng+'|'+ns;if(this.reads.includes(key))return Promise.resolve();return new Promise(r=>{const waits=this.started.get(key)||[];waits.push(r);this.started.set(key,waits);});}
 read(lng,ns,callback){
  const key=lng+'|'+ns;this.reads.push(key);for(const r of this.started.get(key)||[])r();this.started.delete(key);
  const gate=this.gates.get(key)||Promise.resolve();
  gate.then(()=>readFile(new URL(encodeURIComponent(lng)+'/'+encodeURIComponent(ns)+'.json',this.base),'utf8')).then(text=>callback(null,JSON.parse(text)),error=>callback(error,false));
 }
}
