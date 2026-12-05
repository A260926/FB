const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'..');process.chdir(root);
for(const p of ['test/adoption.test.cjs','examples/adoption.cjs'])assert.ok(fs.statSync(p).size>100,p+' must contain executable coverage');
fs.rmSync('out',{recursive:true,force:true});
const test=spawnSync(process.execPath,['--test','--test-reporter=tap','test/adoption.test.cjs'],{encoding:'utf8',timeout:60000});process.stdout.write(test.stdout||'');process.stderr.write(test.stderr||'');assert.equal(test.status,0);assert.match(test.stdout,/# tests [1-9][0-9]*/);assert.match(test.stdout,/# skipped 0/);
const result=require('./target-consumer.cjs').run();
const demo=spawnSync(process.execPath,['examples/adoption.cjs'],{encoding:'utf8',timeout:60000});process.stdout.write(demo.stdout||'');process.stderr.write(demo.stderr||'');assert.equal(demo.status,0);
assert.ok(fs.existsSync('out/adoption.json'));const evidence=JSON.parse(fs.readFileSync('out/adoption.json'));assert.equal(evidence.survivingWindows,2);assert.equal(evidence.duplicateWindows,0);
console.log('ADOPTION_OK '+JSON.stringify(result));
