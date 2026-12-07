import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/cues.json',import.meta.url)));
assert.equal(x.show.cues.length,3);assert.equal(x.show.cues[0].followMs,300);assert.equal(x.show.cues[2].changes.lamp.color.release,true);assert.notEqual(x.deviceReplies[0].delayMs,x.deviceReplies[1].delayMs);
console.log('case_326d40ca_INPUT_FIXTURE_OK');
