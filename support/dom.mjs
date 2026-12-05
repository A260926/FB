import './register.mjs';
import {JSDOM} from '../vendor/node_modules/jsdom/lib/api.js';
import * as timers from 'node:timers';
const dom=new JSDOM('<!doctype html><html><body></body></html>',{url:'http://forms.local/',pretendToBeVisual:true});
export const window=dom.window;
export const document=window.document;
for(const key of ['window','document','navigator','HTMLElement','Element','Node','Event','CustomEvent','KeyboardEvent','MouseEvent','FormData']) {
 const value=key==='window'?window:key==='document'?document:window[key];
 Object.defineProperty(globalThis,key,{configurable:true,writable:true,value});
}
// Track the production component's polling/status timers for test teardown.
const timeouts=new Set(),intervals=new Set();
globalThis.setTimeout=(fn,delay,...args)=>{let id;id=timers.setTimeout(()=>{timeouts.delete(id);fn(...args);},delay);timeouts.add(id);return id;};
globalThis.clearTimeout=id=>{timeouts.delete(id);timers.clearTimeout(id);};
globalThis.setInterval=(fn,delay,...args)=>{const id=timers.setInterval(fn,delay,...args);intervals.add(id);return id;};
globalThis.clearInterval=id=>{intervals.delete(id);timers.clearInterval(id);};
process.env.COMPONENT_LIBRARY='PREACT';
export const autocomplete=(await import('../src/wrapper.js')).default;
export const flush=async()=>{await new Promise(resolve=>timers.setTimeout(resolve,0));await new Promise(resolve=>timers.setTimeout(resolve,0));};
export const closeDOM=()=>{for(const id of timeouts)timers.clearTimeout(id);for(const id of intervals)timers.clearInterval(id);dom.window.close();for(const key of ['setTimeout','clearTimeout','setInterval','clearInterval'])globalThis[key]=timers[key];};
