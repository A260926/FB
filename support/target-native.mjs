import assert from 'node:assert/strict';import {randomUUID} from 'node:crypto';import {startWindow,until} from './worker-client.mjs';
const entry=new URL('./target-worker.mjs',import.meta.url),channel=randomUUID(),workers=[];
try{const host=await startWindow({channel,role:'host'},entry);workers.push(host);const a=await startWindow({channel,role:'client',id:'a',workspace:'alpha'},entry);workers.push(a);const b=await startWindow({channel,role:'client',id:'b',workspace:'alpha'},entry);workers.push(b);
 const result=await a.ask('submit',{requestId:'native-1',link:'deskdoc://open/alpha/intro?anchor=native'});assert.equal(result.status,'opened');assert.equal(result.owner,'a');
 const sa=await until(()=>a.ask('snapshot'),s=>s.renders===1);const sb=await b.ask('snapshot');assert.equal(sa.current.doc,'intro');assert.equal(sa.current.anchor,'native');assert.equal(sa.focuses,1);assert.equal(sb.renders,0);
 const duplicate=await host.ask('submit',{requestId:'native-1',link:'deskdoc://open/alpha/intro?anchor=native'});assert.deepEqual(duplicate,result);assert.equal((await a.ask('snapshot')).renders,1);
 console.log('NATIVE dispatch sysend workers: unique owner=a renders=1 other=0 duplicate=stable');
}finally{await Promise.all(workers.map(w=>w.close()));}
