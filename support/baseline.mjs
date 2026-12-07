import barba from '/src/core';
import {deferred,until,mountA} from './fixture.mjs';
export const cases={async baseline(check){
 const a=mountA(),input=a.querySelector('input');input.value='edited in A';
 const leave=deferred(),enter=deferred();let reachedLeave=false,reachedEnter=false,trace=[];
 barba.init({prefetchIgnore:true,debug:true,transitions:[{
  leave(data){trace.push('leave:'+data.current.namespace);reachedLeave=true;return leave.promise;},
  enter(data){trace.push('enter:'+data.next.namespace);reachedEnter=true;check(a.isConnected,'A retained while entering B');check(data.next.container.isConnected,'B attached before enter');return enter.promise;},
  after(){trace.push('after');}
 }]});
 await until(()=>!barba.transitions.isRunning);
 check(barba.data.current.container===a,'init binds real A');
 const navigation=barba.go(location.origin+'/b');await until(()=>reachedLeave);
 check(barba.transitions.isRunning,'real transition waiting');check(a.isConnected,'A retained during leave');check(input.value==='edited in A','live input retained');
 leave.resolve();await until(()=>reachedEnter);check(barba.data.next.namespace==='b','XHR HTML parsed as B');check(document.title==='Page B','upstream title updated');
 enter.resolve();await navigation;
 check(!a.isConnected,'A removed after enter');check(barba.data.current.namespace==='b','current reset to B');check(barba.data.current.container.querySelector('input').value==='b','response input exists');
 check(!barba.transitions.isRunning,'transition released');check(trace.join(',')==='leave:a,enter:b,after','lifecycle order');check(history.state.from==='barba','real history used');
 barba.destroy();check(!document.querySelector('[data-barba="wrapper"]').hasAttribute('aria-live'),'destroy clears wrapper');document.querySelector('[data-barba="wrapper"]').remove();
}};
