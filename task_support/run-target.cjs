'use strict';
require('./load-source.cjs');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {spawnSync} = require('node:child_process');
const file=path.resolve(__dirname,'../tests/target-switch.cjs');
assert.ok(fs.statSync(file).size>0,'missing target tests');
const cases=require(file);
assert.ok(Array.isArray(cases)&&cases.length>=3,'no cases');
(async()=>{
 const names=new Set();const groups=new Map(['candidates','events','playout'].map(x=>[x,{cases:0,checks:0}]));
 for(const c of cases){
  assert.ok(groups.has(c.group)&&typeof c.name==='string'&&typeof c.run==='function');
  const id=c.group+'/'+c.name;assert.ok(!names.has(id));names.add(id);
  let checks=0;
  await c.run((value,message)=>{assert.ok(value,message);checks++;});
  assert.ok(checks>0,'case has no assertions: '+id);
  const g=groups.get(c.group);g.cases++;g.checks+=checks;
 }
 for(const [name,g] of groups){assert.ok(g.cases>0&&g.checks>0);console.log(`GROUP ${name} cases=${g.cases} checks=${g.checks} COMPLETE`);}
 const demo=path.resolve(__dirname,'../examples/target-switch.cjs');assert.ok(fs.statSync(demo).size>0);
 const r=spawnSync(process.execPath,['--require',path.resolve(__dirname,'load-source.cjs'),demo],{encoding:'utf8',timeout:45000});
 process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');assert.equal(r.status,0);assert.match(r.stdout,/^HLS_SWITCH_DEMO_OK$/m);
 console.log('TARGET_COMPLETE cases='+cases.length);
})().catch(e=>{console.error(e);process.exitCode=1;});
