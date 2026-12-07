import {parseDeepLink} from './deeplink.mjs';
export function createWindow({bus,id,workspace,load,render=()=>{},focus=()=>{}}) {
  let current=null,closed=false;const events=[];
  const unsubscribe=bus.subscribe(message=>{
    if(message.kind!=='open'||message.workspace!==workspace||closed)return;
    Promise.resolve().then(()=>load(message.doc)).then(document=>{
      if(closed)return;
      current={...document,doc:message.doc,anchor:message.anchor,requestId:message.requestId};
      events.push({kind:'render',id,requestId:message.requestId,doc:message.doc});
      render(current);focus();
    }).catch(error=>events.push({kind:'load-error',message:error.message}));
  });
  return {
    submit(requestId,text){if(closed)throw Error('Closed window');bus.send({kind:'open',requestId,...parseDeepLink(text)});},
    snapshot(){return {id,workspace,current,events:events.slice(),closed};},
    dispose(){closed=true;current=null;unsubscribe();}
  };
}
