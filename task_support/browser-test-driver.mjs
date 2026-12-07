import assert from 'node:assert/strict';
import test from 'node:test';
import {withPage} from './browser.mjs';
import {check} from './check.mjs';
import {cases} from '../tests/browser-review.mjs';

assert.ok(Array.isArray(cases)&&cases.length>0,'browser cases must be a nonempty array');
const names=new Set();
for(const entry of cases) {
  assert.ok(entry&&typeof entry.name==='string'&&entry.name.trim(),'browser case needs a name');
  assert.ok(!names.has(entry.name),'duplicate browser case name');names.add(entry.name);
  assert.ok(!('skip' in entry)&&!('todo' in entry),'browser cases cannot skip or todo');
  assert.equal(typeof entry.run,'function','browser case needs run({page, check})');
}
for(const entry of cases) test(entry.name,async()=>{
  let assertions=0;
  await withPage(async page=>{
    await entry.run({page,check(condition,message){check('browser',condition,message);assertions++;}});
  });
  assert.ok(assertions>0,`browser case ${entry.name} executed zero assertions`);
});
