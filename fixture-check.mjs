import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/scenes.json',import.meta.url)));
assert.equal(x.rules.length,2);assert.equal(x.snapshot.revision,1);assert.equal(x.devices.hvac.interlocks[0].length,2);assert.equal(x.current.hvac.heat,false);
console.log('case_c9c1fde8_INPUT_FIXTURE_OK');
