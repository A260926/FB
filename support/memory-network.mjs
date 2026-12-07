// Deterministic transport fixture: broadcast delivery and microtask pumping only.
// It contains no dispatcher, recipient-selection or request-state logic.
export function createNetwork() {
  const endpoints=new Map(),queue=[],held=[];let filter=()=>false;
  return {
    bus(name){if(endpoints.has(name))throw Error('duplicate endpoint');const listeners=new Set();endpoints.set(name,listeners);return {send(message){for(const target of endpoints.keys()){const item={from:name,to:target,message:structuredClone(message)};(filter(item)?held:queue).push(item);}},subscribe(fn){listeners.add(fn);return()=>listeners.delete(fn);},dispose(){listeners.clear();endpoints.delete(name);}};},
    hold(predicate){filter=predicate;},release(predicate=()=>true){for(let i=0;i<held.length;){if(predicate(held[i]))queue.push(...held.splice(i,1));else i++;}},
    async settle(){for(let n=0;n<2000;n++){await Promise.resolve();if(!queue.length){await new Promise(resolve=>setImmediate(resolve));if(!queue.length)return;continue;}const next=queue.shift();for(const fn of [...(endpoints.get(next.to)||[])])fn(structuredClone(next.message));}throw Error('transport did not quiesce');},
    pending(){return {queued:queue.length,held:held.length};}
  };
}
export function deferred(){let resolve,reject;const promise=new Promise((a,b)=>{resolve=a;reject=b;});return {promise,resolve,reject};}
