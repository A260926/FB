import assert from 'node:assert/strict';
import {stat,rm,mkdir,writeFile} from 'node:fs/promises';
import {runCases,runObservedExample} from './exercise.mjs';
import {browserReplay} from './browser.mjs';
import {runBaseline} from '../tests/baseline.mjs';
const mode=process.argv[2];
assert(['baseline','target','browser','browser-baseline'].includes(mode),'use baseline|target|browser|browser-baseline');
if(mode==='baseline') {
  const value=await runBaseline();assert(value.checks>0);
  console.log(`BASELINE CHECK: ${value.summary}; checks=${value.checks}`);
} else if(mode.startsWith('browser')) {
  const value=await browserReplay(mode==='browser'?'target':'baseline');
  assert(value.checks>0);console.log(`BROWSER CHECK: ${value.summary}; checks=${value.checks}`);
} else {
  for(const path of ['vendor/nanostores/effect-latest/index.js','vendor/nanostores/effect-latest/index.d.ts','tests/latest-effect.test.mjs','examples/preview.mjs']) assert((await stat(path)).size>20,`missing or empty ${path}`);
  const {runTarget}=await import('../tests/target.mjs');
  const value=await runTarget();assert(value.checks>0);
  console.log(`TARGET CHECK: ${value.summary}; checks=${value.checks}`);
  const {runTests}=await import('../tests/latest-effect.test.mjs');
  const counts=await runCases(runTests);
  console.log('NEW TESTS',JSON.stringify(counts));
  await rm('.output',{recursive:true,force:true});await mkdir('.output');
  const {runExample}=await import('../examples/preview.mjs');
  const result=await runObservedExample(runExample);
  await writeFile('.output/example.json',JSON.stringify(result,null,2)+'\n');
  console.log('TARGET observed new tests and fresh example: OK');
}
