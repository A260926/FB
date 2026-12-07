import test from 'node:test';
import assert from 'node:assert/strict';
export function group(name,body){
 test(name,async()=>{
  let checks=0;
  const c={check(value,message='content check'){checks++;assert.ok(value,message)},equal(actual,expected){checks++;assert.deepEqual(actual,expected)}};
  await body(c);
  assert.ok(checks>0,'group executed no content checks');
  console.log(`TASK_GROUP_DONE ${name} checks=${checks}`);
 });
}
