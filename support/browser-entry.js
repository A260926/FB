let checks=0;const messages=[];const check=(condition,message)=>{checks++;if(!condition)throw Error(message);messages.push(message);};
const mode=new URL(location.href).searchParams.get('mode')||'baseline';
try{
 const details=await(await import('/tests/baseline.browser.js')).run(check);
 if(mode==='target'){
  await(await import('/support/target.browser.js')).run(check);const before=checks;
  await(await import('/tests/rebind.browser.js')).run(check);if(checks===before)throw Error('new test did not assert');
  const {createHost}=await import('/src/host.js'),h=await createHost();
  const replay=await(await import('/examples/rebind-replay.js')).run(h);check(Array.isArray(replay)&&replay.length>0,'replay events');await h.destroy();
 }
 document.getElementById('report').textContent=btoa(unescape(encodeURIComponent(JSON.stringify({ok:true,mode,checks,messages,details}))));
}catch(e){document.getElementById('report').textContent=btoa(unescape(encodeURIComponent(JSON.stringify({ok:false,error:e.stack,checks,messages}))));}
