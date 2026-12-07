const {File}=require('node:buffer');
function installBrowser(){const keys=['window','XMLHttpRequest','File','Blob','FileList'];const old=Object.fromEntries(keys.map(k=>[k,global[k]]));const requests=[];
class XHR{constructor(){this.listeners={};this.headers={};this.upload={addEventListener(){}};this.readyState=0;this.status=0;this.responseText='';this.controller=new AbortController()}
addEventListener(n,fn){(this.listeners[n]??=[]).push(fn)}removeEventListener(n,fn){this.listeners[n]=(this.listeners[n]||[]).filter(f=>f!==fn)}emit(n,event={}){for(const fn of this.listeners[n]||[])fn(event)}
open(method,url){this.method=method;this.url=url;this.readyState=1}setRequestHeader(k,v){this.headers[k]=v}abort(){this.aborted=true;this.readyState=0;this.controller.abort()}
async send(body){requests.push({method:this.method,url:this.url,bodySize:body?.size??body?.byteLength??0});try{const res=await fetch(this.url,{method:this.method,headers:this.headers,body:this.method==='GET'?undefined:body,signal:this.controller.signal});this.status=res.status;this.responseText=await res.text();this.readyState=4;if(!this.aborted)this.emit('load');}catch(e){if(!this.aborted){this.status=0;this.readyState=4;this.emit('error',{error:e})}}}}
global.File=File;global.FileList=class{};global.window={File,Blob:global.Blob,FileList:global.FileList,navigator:{},document:{createElement(){return{}}}};global.XMLHttpRequest=XHR;
return{requests,File,restore(){for(const k of keys){if(old[k]===undefined)delete global[k];else global[k]=old[k]}}};}
module.exports={installBrowser};
