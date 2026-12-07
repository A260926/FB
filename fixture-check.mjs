import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/announcements.json',import.meta.url)));
assert.equal(x.notices.length,4);assert.equal(x.notices[0].text,x.notices[1].text);assert.notEqual(x.notices[0].entity,x.notices[1].entity);assert(x.notices.some(n=>n.priority==='assertive'));
console.log('case_c3ca02c0_INPUT_FIXTURE_OK');
