// Test transport: no development server is needed for this browser runtime slice.
class Socket { static OPEN=1; constructor(){this.OPEN=1;this.readyState=1;Socket.current=this;this.handlers={};} addEventListener(k,f){this.handlers[k]=f;} send(){} }
window.WebSocket=Socket;
const mode=new URL(location).searchParams.get('mode');
const runtime=new URL(location).searchParams.get('runtime');
const counts={};
let current='baseline';
function check(ok,message){counts[current]=(counts[current]||0)+1;if(!ok)throw Error(message);}
const until=async fn=>{for(let i=0;i<150;i++){if(fn())return;await new Promise(r=>setTimeout(r,10));}throw Error('browser condition timed out');};
try {
  const api=await import(runtime==='dev'?'/src/client.js':'/src/client-prod.js');
  if(mode==='baseline'){
    const {showPreview}=await import('/app/preview.js');
    const p=showPreview(api,document.querySelector('#host'));
    await until(()=>getComputedStyle(p).color==='rgb(0, 0, 180)');
    check(document.querySelectorAll('link[rel=stylesheet]').length===2,'two production styles');
    api.style('/fixtures/theme.css','/theme.css');
    check(document.querySelectorAll('link[rel=stylesheet]').length===2,'existing style deduplication');
    if(runtime==='dev')check(document.querySelectorAll('link')[1].href.includes('t='),'development href update');
    check(getComputedStyle(p).color==='rgb(0, 0, 180)','normal preview cascade');
  }else{
    const {consume}=await import('/task_support/consumer.js');
    await consume(api,{check,until,host:document.querySelector('#host')});
    const tests=await import('/tests/scopes.target.js');
    const {runGroups}=await import('/task_support/groups.js');
    Object.assign(counts, await runGroups(tests,{api,until,Socket,host:document.querySelector('#host'),runtime}));
    current='example';
    const {mountDemo}=await import('/examples/scopes.js');
    const demo=await mountDemo(document.querySelector('#host'),api);
    check(typeof demo?.dispose==='function','example dispose');
    const home=document.querySelector('[data-view="home"]');
    const detail=document.querySelector('[data-view="detail"]');
    check(home&&detail,'example view controls');home.click();
    await until(()=>getComputedStyle(document.querySelector('[data-sample]')).color==='rgb(0, 0, 180)');
    detail.click();
    await until(()=>getComputedStyle(document.querySelector('[data-sample]')).color==='rgb(0, 140, 0)');
    check(true,'real example computed styles');demo.dispose();
  }
  document.querySelector('#result').textContent=JSON.stringify({ok:true,runtime,mode,counts});
}catch(e){document.querySelector('#result').textContent=JSON.stringify({ok:false,error:String(e.stack||e),counts});}
