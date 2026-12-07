import assert from 'node:assert/strict';import {mkdirSync,writeFileSync} from 'node:fs';
import {createDispatcher} from '../app/dispatcher.mjs';import {createWindow} from '../app/window.mjs';import {createNetwork,deferred} from './memory-network.mjs';
const net=createNetwork(),hostBus=net.bus('host'),dispatcher=createDispatcher({bus:hostBus});
const counts={a:0,b:0,z:0},renders={a:[],b:[],z:[]},focuses={a:0,b:0,z:0};let wait=null;
function make(id,workspace){return createWindow({bus:net.bus(id),id,workspace,load(doc){counts[id]++;if(id==='a'&&wait)return wait.promise;return Promise.resolve({title:doc.toUpperCase(),text:'content '+doc});},render(view){renders[id].push(view);},focus(){focuses[id]++;}});}
const a=make('a','alpha'),b=make('b','alpha'),z=make('z','beta');
try{
 const ready=[a.ready(),b.ready(),z.ready()];await net.settle();await Promise.all(ready);
 b.setFocused(true);await net.settle();
 const first=a.submit('r1','deskdoc://open/alpha/intro?anchor=top');await net.settle();const one=await first;
 assert.equal(one.status,'opened');assert.equal(one.owner,'b');assert.deepEqual(counts,{a:0,b:1,z:0});assert.equal(renders.b.length,1);assert.equal(focuses.b,1);
 const same=dispatcher.submit('r1','deskdoc://open/alpha/intro?anchor=top');await net.settle();assert.deepEqual(await same,one);assert.equal(counts.b,1);
 const current=b.snapshot().current;b.setFocused(false);a.setFocused(true);await net.settle();
 const reuse=dispatcher.submit('r2','deskdoc://open/alpha/intro?anchor=next');await net.settle();assert.equal((await reuse).owner,'b');assert.equal(counts.b,1);assert.equal(renders.b.length,1);assert.strictEqual(b.snapshot().current,current);assert.equal(current.anchor,'next');assert.equal(focuses.b,2);
 wait=deferred();const canceled=dispatcher.submit('r3','deskdoc://open/alpha/api');await net.settle();assert.equal(dispatcher.cancel('r3'),true);await net.settle();assert.equal((await canceled).status,'canceled');wait.resolve({title:'API',text:'late'});await net.settle();assert.equal(renders.a.length,0);assert.equal(dispatcher.cancel('r3'),false);
 wait=deferred();const handoff=dispatcher.submit('r4','deskdoc://open/alpha/usage');await net.settle();a.dispose();await net.settle();const four=await handoff;assert.equal(four.status,'opened');assert.equal(four.owner,'b');wait.resolve({title:'USAGE',text:'obsolete'});await net.settle();assert.equal(renders.a.length,0);assert.equal(b.snapshot().current.doc,'usage');assert.equal(renders.z.length,0);
 const conflict=assert.rejects(dispatcher.submit('r1','deskdoc://open/alpha/api'));await net.settle();await conflict;
 mkdirSync('out',{recursive:true});writeFileSync('out/dispatch.json',JSON.stringify({firstOwner:one.owner,reusedLoads:1,canceled:'r3',handoffOwner:four.owner,obsoleteRenders:renders.a.length,betaRenders:renders.z.length}));
 console.log('DEMO dispatch: owner=b reuse=1 cancel=r3 handoff=b obsolete=0 beta=0');
}finally{a.dispose();b.dispose();z.dispose();dispatcher.dispose();hostBus.dispose();}
