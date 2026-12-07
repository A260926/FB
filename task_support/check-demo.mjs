import fs from 'node:fs';
import assert from 'node:assert/strict';
const data=JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
assert.deepEqual(data.uids,[1,2,3]);
assert.equal(data.uid_next,4);
assert.deepEqual(data.bodies,['first','second','third'].map(n=>fs.readFileSync(`fixtures/${n}.eml`,'utf8')));
console.log('DEMO_BATCH_OK messages=3 uids=ordered bodies=exact');
