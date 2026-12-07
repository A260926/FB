export function createLayerStore(){
  const layers=new Map(),listeners=new Set();let serial=0;
  const snapshot=()=>[...layers.values()];
  const notify=()=>{for(const fn of [...listeners])fn(snapshot());};
  function close(id){
    if(!layers.has(id))return;
    const doomed=new Set([id]);for(const item of layers.values())if(doomed.has(item.parentId))doomed.add(item.id);
    for(const key of doomed)layers.delete(key);notify();
  }
  return {snapshot,open({id,parentId=null,label=id}){
    if(layers.has(id))throw new Error('Already open: '+id);
    if(parentId!==null&&!layers.has(parentId))throw new Error('Missing parent: '+parentId);
    const entry=Object.freeze({id,parentId,label,serial:++serial});layers.set(id,entry);notify();return entry;
  },close,subscribe(fn){listeners.add(fn);return()=>listeners.delete(fn);},destroy(){layers.clear();notify();listeners.clear();}};
}
