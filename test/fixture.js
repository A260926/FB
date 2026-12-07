function check(value,message){if(!value)throw new Error(message);}
async function start(){
 const {createRouter,createBrowserHistory}=window.RouterLib;
 const loads=[];
 const history=createBrowserHistory({window});
 const router=createRouter({history,window,routes:[{id:'page',path:'/:id',loader:({request})=>{const p=new URL(request.url).pathname;loads.push(p);return p;}}],hydrationData:{loaderData:{page:'/a'}}}).initialize();
 router.subscribe(state=>{document.querySelector('#view').textContent=state.location.pathname;});
 async function wait(predicate){
  const deadline=performance.now()+3000;
  while(!predicate()){if(performance.now()>deadline)throw new Error('wait timed out: '+JSON.stringify({url:location.pathname,idx:window.history.state?.idx,route:router.state.location.pathname,blockers:[...router.state.blockers.entries()]}));await new Promise(r=>setTimeout(r,5));}
 }
 return {router,history,loads,wait};
}
window.runCase=async function(name){
 const {router,loads,wait}=await start();
 try{
  if(name==='push-replace-pop'){
   const initialLength=window.history.length;
   await router.navigate('/b',{state:{panel:'b'}});
   check(location.pathname==='/b'&&window.history.state.idx===1,'PUSH index');
   await router.navigate('/c',{replace:true,state:{panel:'c'}});
   check(window.history.length===initialLength+1&&window.history.state.usr.panel==='c','REPLACE must preserve length and user state');
   await router.navigate('/d');
   router.navigate(-1);await wait(()=>router.state.location.pathname==='/c'&&router.state.navigation.state==='idle');
   check(window.history.state.idx===1,'back index');
   router.navigate(1);await wait(()=>router.state.location.pathname==='/d'&&router.state.navigation.state==='idle');
   check(window.history.state.idx===2,'forward index');
   return {name,url:location.pathname,route:router.state.location.pathname,idx:window.history.state.idx,loads:loads.slice(),lengthDelta:window.history.length-initialLength};
  }
  if(name==='single-blocker'){
   await router.navigate('/b');await router.navigate('/c');loads.length=0;
   router.getBlocker('editor',()=>true);
   router.navigate(-1);
   await wait(()=>router.state.blockers.get('editor')?.state==='blocked'&&location.pathname==='/c'&&window.history.state.idx===2);
   check(router.state.location.pathname==='/c'&&loads.length===0,'blocked POP must not load or commit');
   router.state.blockers.get('editor').proceed();
   await wait(()=>router.state.location.pathname==='/b'&&router.state.navigation.state==='idle');
   check(window.history.state.idx===1&&loads.join(',')==='/b','proceed must replay POP once');
   router.navigate(1);await wait(()=>router.state.blockers.get('editor')?.state==='blocked'&&location.pathname==='/b'&&window.history.state.idx===1);
   router.state.blockers.get('editor').reset();
   check(router.state.location.pathname==='/b'&&loads.length===1,'reset must retain current route');
   return {name,url:location.pathname,route:router.state.location.pathname,idx:window.history.state.idx,loads:loads.slice(),blocker:router.state.blockers.get('editor').state};
  }
  throw new Error('Unknown case '+name);
 }finally{router.dispose();}
};
