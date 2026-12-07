import assert from 'node:assert/strict';
import {writeFileSync} from 'node:fs';
const counts={};
export function check(group,condition,message) {
  assert.ok(['coordinates','structure','continuation','browser'].includes(group),'unknown assertion group');
  assert.equal(typeof condition,'boolean','check expects a computed boolean');
  assert.ok(condition,message);counts[group]=(counts[group]||0)+1;
}
process.on('exit',()=>{if(process.env.REVIEW_CHECK_LOG)writeFileSync(process.env.REVIEW_CHECK_LOG,JSON.stringify(counts));});
