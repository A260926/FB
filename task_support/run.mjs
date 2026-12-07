import fs from 'node:fs';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
import assert from 'node:assert/strict';
import {runNewTests} from './new-tests.mjs';
const root=path.resolve(import.meta.dirname,'..');process.chdir(root);
const reports=path.join(root,'reports');
function command(args,options={}) {
  const r=spawnSync(process.execPath,args,{cwd:root,encoding:'utf8',timeout:90000,...options});
  if(r.stdout)process.stdout.write(r.stdout);if(r.stderr)process.stderr.write(r.stderr);
  if(r.error)throw r.error;if(r.status!==0)throw Error(`${args.join(' ')} exited ${r.status}`);
  return r.stdout;
}
function baseline(){command(['--test','tests/baseline.test.mjs']);}
const mode=process.argv[2];
if(mode==='baseline')baseline();
else if(mode==='browser-baseline')command(['tests/browser-baseline.mjs']);
else if(mode==='target') {
  fs.rmSync(reports,{recursive:true,force:true});fs.mkdirSync(reports,{recursive:true});
  for(const file of ['tests/review.test.mjs','tests/browser-review.mjs','examples/review.mjs'])
    assert.ok(fs.existsSync(file)&&fs.readFileSync(file,'utf8').trim().length>0,`missing or empty ${file}`);
  await runNewTests(root,'tests/review.test.mjs',['coordinates','structure','continuation'],'review');
  command(['task_support/consumer.mjs']);
  command(['task_support/browser-consumer.mjs']);
  await runNewTests(root,'task_support/browser-test-driver.mjs',['browser'],'browser');
  const direct=command(['examples/review.mjs']);
  assert.match(direct,/accepted=1 rejected=1 pending=1/);
  const observed=command(['task_support/example-consumer.mjs']);
  fs.writeFileSync(path.join(reports,'example.log'),direct+observed);
  baseline();console.log('target completed');
} else throw Error('usage: node task_support/run.mjs baseline|browser-baseline|target');
