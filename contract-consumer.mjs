import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {pasteDocument} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/paste.json',import.meta.url)));
const z=pasteDocument(x);assert.deepEqual(z.errors,[]);assert.equal(z.source,'html');assert(z.warnings.length>0);const text=n=>n.type==='text'?n.text:(n.children??[]).map(text).join('');assert(text(z.document).includes('A & B'));assert(!text(z.document).includes('&amp;'));assert.equal(x.document.children[0].children[0].text,'起点');
console.log('case_72af729d_CONSUMER_OK');
