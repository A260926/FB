import assert from 'node:assert/strict';import {createServer} from '../server/http.mjs';
const s=createServer();await new Promise(r=>s.listen(0,'127.0.0.1',r));const base='http://127.0.0.1:'+s.address().port;
try{let checks=0;const post=async op=>{const r=await fetch(base+'/api/operations',{method:'POST',body:JSON.stringify(op)});assert.equal(r.status,200);checks++;return r.json();};
const op={kind:'create',account:'alice',opId:'fixture-create-1',body:'压力正常'};const first=await post(op);const retry=await post(op);assert.deepEqual(retry,first);checks++;
await post({kind:'patch',account:'alice',serverId:first.serverId,opId:'fixture-patch-1',body:'复查完成'});
const forms=await (await fetch(base+'/api/forms?account=alice')).json();assert.equal(forms.length,2);checks++;assert.equal(forms.find(x=>x.serverId===first.serverId).body,'复查完成');checks++;
assert.equal(forms.find(x=>x.serverId==='form-10').body,'已提交的巡检');checks++;assert.equal((await (await fetch(base+'/api/forms?account=bob')).json()).length,0);checks++;
const guest=await fetch(base+'/api/operations',{method:'POST',body:JSON.stringify({...op,account:'guest'})});assert.equal(guest.status,401);checks++;
console.log('BASELINE HTTP production checks='+checks+' create=1 duplicate=stable patch=1 accounts=isolated');
}finally{await new Promise(r=>s.close(r));}
