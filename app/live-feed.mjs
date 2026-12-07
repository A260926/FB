// A page-scoped production consumer of the upstream EventSource implementation.
export function createLiveFeed({url,render,EventSource=globalThis.EventSourcePolyfill,options={}}) {
  const source=new EventSource(url,options);
  let destroyed=false;
  const onMessage=event=>{if(!destroyed)render({id:event.lastEventId,text:event.data});};
  source.addEventListener('message',onMessage);
  return {source,destroy(){if(destroyed)return;destroyed=true;source.removeEventListener('message',onMessage);source.close();}};
}
