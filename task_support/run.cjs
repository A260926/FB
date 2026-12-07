'use strict';
const fs=require('node:fs');
const fsp=require('node:fs/promises');
const path=require('node:path');
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const {withServer,post}=require('./http.cjs');
const {parts}=require('../fixtures/request.cjs');
async function main() {
  let completed=false;
  process.on('exit',code=>{if(!completed && code===0){console.error('incomplete target run');process.exitCode=1;}});
  const mode=process.argv[2] || 'target';
  assert.ok(['baseline','target'].includes(mode));
  await require('../test/baseline.cjs').run();
  if(mode==='target') {
    for(const name of ['test/admission.cjs','examples/admission.cjs'])assert.ok(fs.existsSync(name)&&fs.statSync(name).size>0,'missing/empty '+name);
    const suite=require('../test/admission.cjs');
    for(const group of ['prefix','flow','failure','http']) {
      assert.equal(typeof suite[group],'function','missing '+group);
      let checks=0;
      const t={check(v,m){checks++;assert.ok(v,m);},equal(a,b,m){checks++;assert.equal(a,b,m);},deepEqual(a,b,m){checks++;assert.deepEqual(a,b,m);}};
      await suite[group](t);assert.ok(checks>0,'no assertions in '+group);console.log('GROUP '+group+' assertions='+checks);
    }
    // This consumer uses the actual HTTP route, independently of the new suite.
    let calls=0;
    await withServer({fileAdmission:{prefixBytes:5,decide(info,prefix,signal){calls++;assert.equal(signal.aborted,false);return Promise.resolve(prefix.toString()==='ASSET');}}},async url=>{
      const r=await post(url,parts);assert.equal(r.status,200);assert.equal(calls,3);
      assert.deepEqual(r.body.files.asset.map(f=>f.originalFilename),['keep.bin','tail.bin']);
      assert.deepEqual(r.body.skipped,[{name:'asset',originalFilename:'reject.bin'}]);
      for(const f of r.body.files.asset)assert.deepEqual(await fsp.readFile(f.path),Buffer.from(parts.find(p=>p.filename===f.originalFilename).body));
      const out=path.resolve('.output/admission.json');fs.mkdirSync(path.dirname(out),{recursive:true});fs.rmSync(out,{force:true});
      const child=spawnSync(process.execPath,['examples/admission.cjs',url,out],{encoding:'utf8',timeout:15000});
      process.stdout.write(child.stdout || '');process.stderr.write(child.stderr || '');assert.equal(child.status,0,'example failed');
      assert.ok(fs.existsSync(out)&&fs.statSync(out).size>0,'fresh example output missing');
      const example=JSON.parse(fs.readFileSync(out,'utf8'));assert.equal(example.status,200);assert.equal(example.body.files.asset.length,2);assert.equal(example.body.skipped.length,1);assert.equal(calls,6);
      console.log('CONSUMER accepted=2 skipped=1 prefix-calls=6 example=fresh');
    });
  }
  console.log('COMPLETE CHECK '+mode);completed=true;
}
const watchdog=setTimeout(()=>{console.error('runner timeout');process.exit(1);},45000);
main().then(()=>clearTimeout(watchdog),e=>{clearTimeout(watchdog);console.error(e);process.exitCode=1;});
