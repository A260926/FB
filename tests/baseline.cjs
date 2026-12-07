module.exports=async function run({check,createFixture,responseCookie}){
 const f=await createFixture();
 try{
  const initial=await f.request('/init');const cookie=responseCookie(initial);
  check(initial.status===200,'real middleware creates session');
  check(cookie&&decodeURIComponent(cookie).includes('s:demo-sid-1.'),'cookie is signed by production path');
  check(initial.body.sid===initial.body.id,'request and Session id agree');
  check(initial.body.user==='ada'&&initial.body.counter===1,'initial business state');
  const read=await f.request('/read',cookie);
  check(read.body.user==='ada'&&read.body.counter===1,'new request inflates persisted session');
  check(read.body.sid===initial.body.sid,'existing SID reused');
  check(!responseCookie(read),'unmodified nonrolling response does not set cookie');
  await f.request('/modify',cookie);check((await f.request('/read',cookie)).body.counter===2,'res.end persists modifications');
  await f.request('/save-twice',cookie);check((await f.request('/read',cookie)).body.counter===4,'explicit save followed by mutation saved at end');
  check((await f.request('/reload',cookie)).body.counter===4,'reload replaces unsaved request snapshot');
  const gate=f.gate('delayed');const held=f.request('/hold?gate=delayed&counter=8&action=save',cookie);const entered=await gate.entered;
  check(entered.counter===4,'real overlapping request admitted before release');
  await f.request('/modify',cookie);gate.release();const late=await held;
  check(late.body.counter===8,'deferred explicit save runs on admitted request');
  check((await f.request('/read',cookie)).body.counter===8,'legacy last writer semantics confirmed');
  const bad=await f.request('/read',cookie.slice(0,-1)+'!');
  check(bad.body.user===null,'invalid signature cannot load business session');
  check(!responseCookie(bad),'saveUninitialized false preserves anonymous request');
  const regenerated=await f.request('/regenerate',cookie);const newCookie=responseCookie(regenerated);
  check(regenerated.body.sid!==initial.body.sid&&Boolean(newCookie),'legacy regenerate creates different SID');
  check(regenerated.body.user==='grace'&&regenerated.body.counter===0,'legacy regenerate does not carry prior business state');
  check((await f.request('/read',cookie)).body.user===null,'old SID missing after regenerate');
  check((await f.request('/read',newCookie)).body.user==='grace','regenerated state persisted');
  const logout=await f.request('/destroy',newCookie);check(logout.body.user===null,'destroy removes request session');
  check((await f.request('/read',newCookie)).body.user===null,'destroy removes stored identity');
 }finally{await f.close();}
 const rolling=await createFixture({rolling:true});let touched=0;const original=rolling.store.touch;
 rolling.store.touch=function(...args){touched++;return original.apply(this,args);};
 try{
  const init=await rolling.request('/init');const cookie=responseCookie(init);
  const read=await rolling.request('/read',cookie);
  check(responseCookie(read)===cookie,'rolling emits current signed SID');
  check(touched===1,'unmodified response calls actual MemoryStore.touch');
 }finally{await rolling.close();}
 return 'CHECK_BASELINE: signed-cookie/inflate/save/reload/parallel/regenerate/destroy/touch verified';
};
