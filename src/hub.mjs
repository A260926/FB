import {EventEmitter} from 'node:events';import cls from '../vendor/cls/context.cjs';
let counter=0;
export function createHub(){const suffix=++counter;const request=cls.createNamespace('requests-'+suffix),tenant=cls.createNamespace('tenants-'+suffix),bus=new EventEmitter();const log=[];
 request.bindEmitter(bus);tenant.bindEmitter(bus);
 function onResult(value){const row={requestId:request.get('id')??null,tenant:tenant.get('name')??null,value,receiver:this===bus};log.push(row);queueMicrotask(()=>log.push({...row,phase:'microtask',requestId:request.get('id')??null,tenant:tenant.get('name')??null}));}
 return {request,tenant,bus,listener:onResult,log,
  subscribe(id,name){request.run(()=>tenant.run(()=>{request.set('id',id);tenant.set('name',name);bus.on('result',onResult);}));},
  async publish(value){const before=log.length;bus.emit('result',value);await new Promise(resolve=>queueMicrotask(resolve));return log.slice(before);},
  close(){bus.removeAllListeners();cls.destroyNamespace(request.name);cls.destroyNamespace(tenant.name);}
 };
}
