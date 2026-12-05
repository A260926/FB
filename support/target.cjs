const fs=require('node:fs'),assert=require('node:assert/strict'),path=require('node:path'),{spawnSync}=require('node:child_process');process.chdir(path.resolve(__dirname,'..'));
for(const file of ['test/membership.test.cjs','examples/membership.cjs'])assert.ok(fs.statSync(file).size>100,file+' must execute real checks');
fs.rmSync('out',{force:true,recursive:true});
const test=spawnSync(process.execPath,['--test','--test-reporter=tap','test/membership.test.cjs'],{encoding:'utf8',timeout:60000});process.stdout.write(test.stdout||'');process.stderr.write(test.stderr||'');assert.equal(test.status,0);assert.match(test.stdout,/# tests [1-9][0-9]*/);assert.match(test.stdout,/# skipped 0/);assert.match(test.stdout,/# todo 0/);assert.match(test.stdout,/# pass [1-9][0-9]*/);assert.match(test.stdout,/# cancelled 0/);
const result=require('./target-consumer.cjs').run();
const demo=spawnSync(process.execPath,['examples/membership.cjs'],{encoding:'utf8',timeout:30000});process.stdout.write(demo.stdout||'');process.stderr.write(demo.stderr||'');assert.equal(demo.status,0);
const evidence=JSON.parse(fs.readFileSync('out/membership.json'));assert.deepEqual(evidence.pathAfterMove,['Outer','B','a']);assert.equal(evidence.restoredNodes,7);assert.equal(evidence.restoredEdges,6);
console.log('MEMBERSHIP_OK '+JSON.stringify(result));
