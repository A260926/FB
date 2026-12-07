import assert from 'node:assert/strict';import {randomUUID} from 'node:crypto';import {startWindow,until} from './worker-client.mjs';import {parseDeepLink} from '../app/deeplink.mjs';
assert.deepEqual(parseDeepLink('deskdoc://open/alpha/intro?anchor=first'),{workspace:'alpha',doc:'intro',anchor:'first'});assert.throws(()=>parseDeepLink('https://open/alpha/intro'));
const channel=randomUUID(),workers=[];
try{
 const a=await startWindow({channel,id:'a',workspace:'alpha'});workers.push(a);const b=await startWindow({channel,id:'b',workspace:'beta'});workers.push(b);
 await a.ask('submit',{requestId:'r1',link:'deskdoc://open/alpha/intro?anchor=first'});
 const sa=await until(()=>a.ask('snapshot'),s=>s.renders===1);const sb=await b.ask('snapshot');
 assert.equal(sa.current.title,'Introduction');assert.equal(sa.current.anchor,'first');assert.equal(sa.focuses,1);assert.equal(sb.renders,0);
 const a2=await startWindow({channel,id:'a2',workspace:'alpha'});workers.push(a2);
 await b.ask('submit',{requestId:'r2',link:'deskdoc://open/alpha/api'});
 const first=await until(()=>a.ask('snapshot'),s=>s.renders===2),second=await until(()=>a2.ask('snapshot'),s=>s.renders===1);
 assert.equal(first.current.title,'API reference');assert.equal(second.current.title,'API reference');assert.equal((await b.ask('snapshot')).renders,0);
 console.log('BASELINE sysend workers: alpha intro=1 beta=0; same-workspace api recipients=2; titles and anchors verified');
}finally{await Promise.all(workers.map(w=>w.close()));}
