// A page-scoped production consumer of the upstream EventSource implementation.
// Wires page lifecycle into the source: pagehide/pageshow hold and release the
// 'page' suspend reason, offline/online hold and release the 'offline' reason.
export function createLiveFeed({url,render,EventSource=globalThis.EventSourcePolyfill,options={},eventTarget=globalThis.window,navigator:nav=globalThis.navigator}) {
  const suspendReasons=[...(options.suspendReasons||[])];
  if(nav&&nav.onLine===false&&!suspendReasons.includes('offline'))suspendReasons.push('offline');
  const source=new EventSource(url,{...options,suspendReasons});
  let destroyed=false;
  const onMessage=event=>{if(!destroyed)render({id:event.lastEventId,text:event.data});};
  const onPageHide=()=>source.suspend('page');
  const onPageShow=()=>source.resume('page');
  const onOffline=()=>source.suspend('offline');
  const onOnline=()=>source.resume('offline');
  source.addEventListener('message',onMessage);
  if(eventTarget){
    eventTarget.addEventListener('pagehide',onPageHide);
    eventTarget.addEventListener('pageshow',onPageShow);
    eventTarget.addEventListener('offline',onOffline);
    eventTarget.addEventListener('online',onOnline);
  }
  return {source,destroy(){
    if(destroyed)return;
    destroyed=true;
    if(eventTarget){
      eventTarget.removeEventListener('pagehide',onPageHide);
      eventTarget.removeEventListener('pageshow',onPageShow);
      eventTarget.removeEventListener('offline',onOffline);
      eventTarget.removeEventListener('online',onOnline);
    }
    source.removeEventListener('message',onMessage);
    source.close();
  }};
}
