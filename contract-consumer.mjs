import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {renderMessage} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/messages.json',import.meta.url)));
const a=renderMessage({message:x.messages.en,locale:'en',values:x.values,slots:x.slots});assert.deepEqual(a.errors,[]);assert.equal(a.text,'You and 2 others');assert(a.nodes.some(n=>n.type==='tag'&&n.name==='b'));const b=renderMessage({message:x.messages.ru,locale:'ru',values:x.values,slots:{}});assert.equal(b.text,'3 файла');
console.log('case_e7582b4d_CONSUMER_OK');
