import {readFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {Eta} from '../src/index.ts';
const engine=new Eta({views:fileURLToPath(new URL('./views/',import.meta.url)),cache:true,autoTrim:false,debug:true});
const input=JSON.parse(readFileSync(new URL('./input.json',import.meta.url),'utf8'));
const html=engine.render('main',input);
assert.equal(html.replace(/\s/g,''),'<main>Root[A[A1]][B]</main>');
console.log('ETA_EXISTING_DEMO '+html.trim());
