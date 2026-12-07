import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {stateAt} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/cues.json',import.meta.url)));
const a=stateAt(x.show,'q2');assert.equal(a.lamp.level,70);assert.equal(a.lamp.color,'blue');const b=stateAt(x.show,'q1');assert.equal(b.screen.position,'closed');const c=stateAt(x.show,'q3');assert.equal(c.lamp.color,'white');assert.equal(c.lamp.level,70);
console.log('case_326d40ca_CONSUMER_OK');
