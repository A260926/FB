import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {createAnnouncer,send} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/announcements.json',import.meta.url)));
let a=send(createAnnouncer(),{type:'notify',notice:x.notices[0]});assert(a.effects.some(e=>e.type==='speak'&&e.id==='a1'));let b=send(a.state,{type:'notify',notice:x.notices[2]});assert(b.effects.some(e=>e.type==='interrupt'&&e.id==='a1'));assert(b.effects.some(e=>e.type==='speak'&&e.id==='e1'));
console.log('case_c3ca02c0_CONSUMER_OK');
