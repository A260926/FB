const fs=require('node:fs'),vm=require('node:vm'),path=require('node:path');const _=require('../vendor/lodash.min.js');
function harness(){const registrations={},timers=new Map();let serial=0;const angular={noop(){},module(name){const api={name};for(const kind of ['factory','controller','filter','value','constant','config','run'])api[kind]=(n,v)=>{registrations[kind+':'+n]=v;return api};return api}};
const context={angular,_,console:{log(){},error(){}},setTimeout(fn){const id=++serial;timers.set(id,fn);return id},clearTimeout(id){timers.delete(id)},window:{},document:{cookie:''},crypto:require('node:crypto').webcrypto,Uint8Array,localStorage:{getItem(){return null},setItem(){}},confirm:()=>true};context.window=context;vm.createContext(context);
function load(rel){let s=fs.readFileSync(path.join(__dirname,'..',rel),'utf8').replace(/import angular from "angular";/,'').replace(/export default/,'');vm.runInContext(s,context,{filename:rel});}
function create(kind,name,locals){const entry=registrations[kind+':'+name];if(!entry)throw Error('missing '+name);return entry.at(-1)(...entry.slice(0,-1).map(n=>{if(!(n in locals))throw Error('missing injection '+n);return locals[n]}));}
function tick(){const t=timers.entries().next().value;if(!t)throw Error('no scheduled work');timers.delete(t[0]);t[1]();}
return {load,create,tick,context,registrations,timers};}module.exports={harness};
