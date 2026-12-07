import {parentPort,workerData} from 'node:worker_threads';
import {loadSysend} from './sysend-context.mjs';import {createBus} from '../app/transport.mjs';import {createWindow} from '../app/window.mjs';import {createDispatcher} from '../app/dispatcher.mjs';
const runtime=loadSysend(workerData.channel),bus=createBus(runtime.sysend);let renders=0,focuses=0;
const app=workerData.role==='host'?createDispatcher({bus}):createWindow({bus,id:workerData.id,workspace:workerData.workspace,load:async doc=>({title:doc.toUpperCase(),text:doc}),render(){renders++;},focus(){focuses++;}});
parentPort.on('message',async m=>{try{let result;if(m.op==='submit')result=await app.submit(m.requestId,m.link);else if(m.op==='snapshot')result={...app.snapshot(),renders,focuses};else if(m.op==='focused'){app.setFocused(m.value);result=true;}else if(m.op==='close'){app.dispose();bus.dispose();runtime.close();result=true;}else throw Error('unknown operation');parentPort.postMessage({seq:m.seq,result});}catch(error){parentPort.postMessage({seq:m.seq,error:error.message});}});
if(workerData.role!=='host')await app.ready();parentPort.postMessage({ready:true});
