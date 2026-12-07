import assert from 'node:assert/strict';import {rm,mkdir,readFile} from 'node:fs/promises';import {spawnSync} from 'node:child_process';import {openPlan} from '../src/plan.mjs';
await rm('out',{recursive:true,force:true});await mkdir('out');
const r=spawnSync(process.execPath,['examples/rebase-preview.mjs'],{stdio:'inherit'});assert.equal(r.status,0,'example exit');
const actual=JSON.parse(await readFile('out/rebase-preview.json','utf8'));const text=await readFile('fixtures/snapshot.todo','utf8');const session=openPlan(text);session.rename('L3','saved-tip');assert.deepEqual(actual,{text:session.serialize(),snapshot:session.snapshot()});assert.ok(actual.snapshot.nodes.length>3);console.log('EXAMPLE PASS fresh output consumed plan model');
