import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import {run} from 'node:test';

// Both submitted suites run as tests, with separate execution and assertion logs.
export async function runNewTests(root, file, groups, label) {
  const reports=path.join(root,'reports');
  fs.mkdirSync(reports,{recursive:true});
  const countsPath=path.join(reports,`${label}-checks.json`);
  fs.rmSync(countsPath,{force:true});
  const events=[];let passed=0,failed=0,skipped=0;
  const stream=run({files:[path.join(root,file)],env:{...process.env,REVIEW_CHECK_LOG:countsPath},timeout:30000});
  for await(const event of stream) {
    if(event.type==='test:stdout')process.stdout.write(event.data.message);
    if(event.type==='test:stderr')process.stderr.write(event.data.message);
    if(['test:pass','test:fail'].includes(event.type)) {
      events.push({type:event.type,name:event.data.name,skip:event.data.skip||false,todo:event.data.todo||false});
      if(event.type==='test:fail')failed++;else passed++;
      if(event.data.skip||event.data.todo)skipped++;
    }
  }
  fs.writeFileSync(path.join(reports,`${label}-events.json`),JSON.stringify(events,null,2));
  assert.ok(passed>0&&failed===0&&skipped===0,`${label} tests passed=${passed} failed=${failed} skipped=${skipped}`);
  assert.ok(fs.existsSync(countsPath),`${label} tests must execute check assertions`);
  const counts=JSON.parse(fs.readFileSync(countsPath));
  for(const group of groups)assert.ok(Number.isSafeInteger(counts[group])&&counts[group]>0,`${label}: no assertions in ${group}`);
}
