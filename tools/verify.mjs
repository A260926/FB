import{readFile,rm,mkdir}from'node:fs/promises';import{spawnSync}from'node:child_process';import assert from'node:assert/strict';
await mkdir('output',{recursive:true});for(const file of ['output/review.json','output/review.html'])await rm(file,{force:true});
for(const file of ['app/anchor-store.mjs','test/anchors.test.mjs','examples/review-replay.mjs'])assert.ok((await readFile(file,'utf8')).trim().length>40,'missing/empty '+file);
function run(args){const r=spawnSync(process.execPath,args,{encoding:'utf8',timeout:90000,maxBuffer:16*1024*1024});process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');assert.equal(r.status,0,'failed '+args.join(' '));return r.stdout;}
run(['tools/build.mjs']);run(['tools/run-regressions.mjs','test/anchors.test.mjs']);
run(['tools/consumer.mjs']);run(['examples/review-replay.mjs']);
const report=JSON.parse(await readFile('output/review.json','utf8')),html=await readFile('output/review.html','utf8');assert.ok(Array.isArray(report.states)&&report.states.length>=8,'missing replay states');let active=false,orphaned=false,multi=false;
for(const state of report.states){assert.ok(state.label&&state.snapshot.doc?.type==='doc');assert.ok(Array.isArray(state.snapshot.annotations)&&state.snapshot.annotations.length>=3);for(const a of state.snapshot.annotations){assert.ok(a.id&&typeof a.quote==='string');active||=a.status==='active';orphaned||=a.status==='orphaned';multi||=a.fragments.length>1;assert.ok(html.includes(a.id),'comment missing from HTML');}assert.ok(html.includes(state.label),'state missing from HTML');}
assert.ok(active&&orphaned&&multi,'replay must include live, orphaned and split evidence');assert.match(html,/<html|<!doctype html/i);assert.ok(html.length>600);console.log('REVIEW_REPLAY_OK');
