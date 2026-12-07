import {parentPort,workerData} from 'node:worker_threads';import {readFileSync} from 'node:fs';
import {loadSysend} from './sysend-context.mjs';import {createBus} from '../app/transport.mjs';import {createWindow} from '../app/window.mjs';
const runtime=loadSysend(workerData.channel),bus=createBus(runtime.sysend),documents=JSON.parse(readFileSync(new URL('../fixtures/documents.json',import.meta.url)));
let renders=0,focuses=0;
const app=createWindow({bus,id:workerData.id,workspace:workerData.workspace,load:async doc=>{if(!documents[doc])throw Error('not found');return structuredClone(documents[doc]);},render(){renders++;},focus(){focuses++;}});
parentPort.on('message',message=>{try{let result;
 if(message.op==='submit'){app.submit(message.requestId,message.link);result=true;}
 else if(message.op==='snapshot')result={...app.snapshot(),renders,focuses};
 else if(message.op==='close'){app.dispose();bus.dispose();runtime.close();result=true;}
 else throw Error('unknown operation');
 parentPort.postMessage({seq:message.seq,result});
 }catch(error){parentPort.postMessage({seq:message.seq,error:error.message});}});
parentPort.postMessage({ready:true});
