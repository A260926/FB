'use strict';
const fs=require('node:fs');const path=require('node:path');const vm=require('node:vm');
exports.runtime=function runtime() {
  let now=100000,nextID=1;const timers=new Map(),connections=[],errors=[];
  const clock={now:()=>now,pending:()=>timers.size,advance(ms){
    const end=now+ms;let steps=0;
    while(true){const work=[...timers].filter(([id,t])=>t.at<=end).sort((a,b)=>a[1].at-b[1].at||a[0]-b[0])[0];if(!work)break;if(++steps>10000)throw new Error('timer loop');timers.delete(work[0]);now=work[1].at;work[1].fn();}now=end;
  }};
  class Transport {
    open(xhr,start,progress,finish,url,credentials,headers) {
      const wire={url,credentials,headers,start,progress,finish,aborts:0,finishOnAbort:false};connections.push(wire);
      if(Transport.onOpen)Transport.onOpen(wire);
      return {abort(){wire.aborts++;if(wire.finishOnAbort)finish(new Error('abort callback'));}};
    }
  }
  const output={};const context={module:{exports:output},exports:output,Date:{now:()=>now},console:{error:e=>errors.push(String(e))},setTimeout(fn,delay){const id=nextID++;timers.set(id,{fn,at:now+Number(delay)});return id;},clearTimeout(id){timers.delete(id);}};
  vm.createContext(context);vm.runInContext(fs.readFileSync(path.join(__dirname,'../src/eventsource.js'),'utf8'),context,{filename:'src/eventsource.js'});
  return {EventSource:output.EventSourcePolyfill,Transport,clock,connections,errors,open(wire=connections.at(-1)){wire.start(200,'OK','text/event-stream',{});},send(text,wire=connections.at(-1)){wire.progress(text);},finish(error,wire=connections.at(-1)){wire.finish(error);}};
};
