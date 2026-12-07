export function createBus(sysend) {
  const subscribers=new Set();
  const receive=message=>{for(const fn of [...subscribers])fn(message);};
  sysend.on('deskdocs:wire',receive);
  return {
    send(message){sysend.emit('deskdocs:wire',message);},
    subscribe(fn){subscribers.add(fn);return()=>subscribers.delete(fn);},
    dispose(){subscribers.clear();sysend.off('deskdocs:wire',receive);}
  };
}
