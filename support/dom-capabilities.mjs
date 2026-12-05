import assert from 'node:assert/strict';
import http from 'node:http';
import https from 'node:https';
import cp from 'node:child_process';
import {window,closeDOM} from './dom.mjs';
import SyncFetchScriptBuilder from '../vendor/node_modules/happy-dom/lib/fetch/utilities/SyncFetchScriptBuilder.js';
let calls=0;
const patched=[];
for(const [obj,key] of [[http,'request'],[https,'request'],[cp,'execFileSync']]) {
 const original=obj[key];patched.push(()=>obj[key]=original);
 obj[key]=()=>{calls++;throw new Error('Unexpected transport invocation');};
}
try {
 await assert.rejects(window.fetch('https://offline.invalid/'),/HTTPS fetch is unavailable/);
 assert.throws(()=>SyncFetchScriptBuilder.getScript({url:new URL('https://offline.invalid/'),headers:{},method:'GET'}),/HTTPS fetch is unavailable/);
 const xhr=new window.XMLHttpRequest();xhr.open('GET','https://offline.invalid/',false);
 let errors=0; xhr.addEventListener('error',()=>errors++); xhr.send();
 assert.equal(xhr.status,0); assert.equal(errors,1);
 assert.equal(calls,0);
 console.log('DOM_HTTPS_UNSUPPORTED transport_calls=0 async_and_sync_checked=1');
} finally {for(const restore of patched)restore();await closeDOM();}
