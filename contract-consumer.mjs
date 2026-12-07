import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {createScanner,dispatch} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/scanner.json',import.meta.url)));
const a=createScanner(x.config);const b=dispatch(a,{type:'press',switch:'select',at:0});assert.equal(b.committed.length,0);assert.deepEqual(a,createScanner(x.config));const c=dispatch(b.state,{type:'release',switch:'select',at:1});const d=dispatch(c.state,{type:'press',switch:'select',at:100});assert.deepEqual(d.committed,[{id:'water',text:'请给我水'}]);
console.log('case_9595255c_CONSUMER_OK');
