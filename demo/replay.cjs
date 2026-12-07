const {createFixture,responseCookie}=require('../task_support/http-fixture.cjs');
(async()=>{
 const f=await createFixture({rolling:true});
 try{
  const first=await f.request('/init');const cookie=responseCookie(first);console.log('created',first.body);
  const gate=f.gate('pending');const pending=f.request('/hold?gate=pending&counter=7&action=save',cookie);console.log('admitted',await gate.entered);
  console.log('parallel-read',(await f.request('/read',cookie)).body);
  gate.release();console.log('late-save',(await pending).body);
  console.log('read-back',(await f.request('/read',cookie)).body);
  console.log('destroy',(await f.request('/destroy',cookie)).body);
 }finally{await f.close();}
})().catch(err=>{console.error(err);process.exitCode=1;});
