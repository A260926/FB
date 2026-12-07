'use strict';
const Module=require('node:module');const original=Module._load;let count=0;
const proxies=new WeakMap();function wrap(target){if(proxies.has(target))return proxies.get(target);const p=new Proxy(target,{apply(fn,self,args){count++;return Reflect.apply(fn,self,args);},get(fn,key){const v=Reflect.get(fn,key);if(key==='strict')return wrap(v);if(typeof v==='function')return function(...args){count++;return Reflect.apply(v,fn,args);};return v;}});proxies.set(target,p);return p;}
Module._load=function(id,...rest){const value=original.call(this,id,...rest);return ['assert','node:assert','assert/strict','node:assert/strict'].includes(id)?wrap(value):value;};
process.on('exit',()=>console.log('# ASSERT_CALLS '+count));
