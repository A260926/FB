import {Worker} from 'node:worker_threads';
export async function startWindow(data, entry = new URL('./window-worker.mjs',import.meta.url)) {
  const worker=new Worker(entry,{workerData:data});
  const requests=new Map();let seq=0;
  const ready=new Promise((resolve,reject)=>{worker.once('error',reject);worker.on('message',m=>{if(m.ready)resolve();else{const p=requests.get(m.seq);if(p){clearTimeout(p.timer);requests.delete(m.seq);m.error?p.reject(Error(m.error)):p.resolve(m.result);}}});});
  await ready;
  return {ask(op,args={}){return new Promise((resolve,reject)=>{const n=++seq;const timer=setTimeout(()=>{requests.delete(n);reject(Error('worker command timed out'));},5000);requests.set(n,{resolve,reject,timer});worker.postMessage({seq:n,op,...args});});},async close(){try{await this.ask('close');}finally{await worker.terminate();}}};
}
export async function until(read,predicate,ms=3000){const end=Date.now()+ms;while(true){const v=await read();if(predicate(v))return v;if(Date.now()>=end)throw Error('condition timed out');await new Promise(r=>setTimeout(r,5));}}
