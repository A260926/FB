import test from 'node:test';import assert from 'node:assert/strict';
import {mkdtemp,rm,readFile} from 'node:fs/promises';import {tmpdir} from 'node:os';import {join} from 'node:path';import {createServer} from 'node:http';
import {openRawSession} from '../src/raw-session.mjs';import {makeRepository,makeTodo,runTodo} from '../src/git-runner.mjs';import {createHandler} from '../server.mjs';
test('raw session preserves every byte and HTTP save consumes the session',async()=>{
 const dir=await mkdtemp(join(tmpdir(),'workbench-test-'));const text='# note\r\npick aaaaaaa A # subject\r\n';const session=openRawSession(text);const server=createServer(createHandler({session,stateDir:dir}));await new Promise(r=>server.listen(0,'127.0.0.1',r));
 try{const url='http://127.0.0.1:'+server.address().port;assert.equal((await(await fetch(url+'/api/session')).json()).text,text);const next=text+'\n';assert.equal((await(await fetch(url+'/api/text',{method:'POST',body:JSON.stringify({text:next})})).json()).text,next);const r=await fetch(url+'/api/save',{method:'POST'});assert.equal((await r.json()).bytes,Buffer.byteLength(next));assert.equal(await readFile(join(dir,'plan.todo'),'utf8'),next);console.log('BASELINE HTTP bytes='+Buffer.byteLength(next)+' preserved=true');}
 finally{await new Promise(r=>server.close(r));await rm(dir,{recursive:true,force:true});}
});
test('existing runner gives a real Git merge and folded file content',async()=>{
 const dir=await mkdtemp(join(tmpdir(),'workbench-objects-'));try{const o=makeRepository(dir);const result=runTodo(makeTodo(o));assert.equal(result.files['alpha.txt'],'alpha\nfixed\n');assert.equal(result.files['side.txt'],'side\n');assert.equal(result.files['tail.txt'],'tail\n');assert.equal(result.graph.length,4);assert.equal(result.graph[0].parents.length,2);assert.equal(result.graph.filter(n=>n.subject==='Extend alpha').length,0);console.log('BASELINE GIT commits=4 mergeParents=2 folded=true');}finally{await rm(dir,{recursive:true,force:true});}
});
