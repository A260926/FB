import {spawnSync} from 'node:child_process';import {existsSync,statSync,rmSync,readFileSync} from 'node:fs';import assert from 'node:assert/strict';
rmSync('out',{recursive:true,force:true});
for(const file of ['tests/dispatch.test.mjs','examples/dispatch-demo.mjs'])assert.ok(existsSync(file)&&statSync(file).size>0,'missing nonempty '+file);
const run=spawnSync(process.execPath,['support/run-regressions.mjs','tests/dispatch.test.mjs'],{encoding:'utf8',timeout:95000});process.stdout.write(run.stdout||'');process.stderr.write(run.stderr||'');assert.equal(run.status,0,'tests must exit successfully with counted assertions');
for(const file of ['support/target-demo.mjs','support/target-native.mjs','examples/dispatch-demo.mjs']){const result=spawnSync(process.execPath,[file],{encoding:'utf8',timeout:25000});process.stdout.write(result.stdout||'');process.stderr.write(result.stderr||'');assert.equal(result.status,0,'consumer failed '+file);}
const fixed=JSON.parse(readFileSync('out/dispatch.json'));assert.equal(fixed.firstOwner,'b');assert.equal(fixed.obsoleteRenders,0);
const example=JSON.parse(readFileSync('out/window-demo.json'));assert.equal(example.opened,1);assert.equal(example.canceled,1);assert.equal(example.lateRenders,0);assert.ok(Array.isArray(example.owners)&&example.owners.length>0);
console.log('TARGET dispatch tests, production consumer and example passed');
