'use strict';
const path=require('node:path');
const nj=require('../nunjucks');
class ControlledLoader extends nj.Loader {
  constructor(sources,held=[]) {super();this.async=true;this.sources={...sources};this.held=new Set(held);this.pending=[];this.calls=[];}
  resolve(from,to){return path.posix.normalize(path.posix.join(path.posix.dirname(from),to));}
  getSource(name,callback) {
    this.calls.push(name);
    const deliver=(error)=>error?callback(error):callback(null,Object.hasOwn(this.sources,name)?{src:this.sources[name],path:name,noCache:false}:null);
    if(this.held.has(name))this.pending.push({name,deliver});else deliver();
  }
  release(name,error) {const i=this.pending.findIndex(x=>x.name===name);if(i<0)throw Error('No pending load: '+name);this.pending.splice(i,1)[0].deliver(error);}
}
function render(env,name,data){return new Promise((resolve,reject)=>env.render(name,data,(error,out)=>error?reject(error):resolve(out)));}
function renderString(env,text,data){return new Promise((resolve,reject)=>env.renderString(text,data,(error,out)=>error?reject(error):resolve(out)));}
function gates() {
  const pending=[];
  return {pending,filter(value,callback){pending.push({value,callback});},release(value,error){const i=pending.findIndex(x=>x.value===value);if(i<0)throw Error('No pending filter: '+value);pending.splice(i,1)[0].callback(error,error?undefined:value);}};
}
module.exports={nj,ControlledLoader,render,renderString,gates};
