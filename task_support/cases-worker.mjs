import fs from 'node:fs';
import assert from 'node:assert/strict';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
const [file,group,receipt]=process.argv.slice(2);
assert.ok(fs.statSync(file).size>0,'empty test file');
const cases=(await import(pathToFileURL(path.resolve(file)))).default;
assert.ok(Array.isArray(cases)&&cases.length,'zero tests');
const selected=cases.filter(c=>c.group===group);assert.ok(selected.length,'missing group '+group);
let checks=0;
for(const c of selected){assert.ok(typeof c.name==='string'&&c.name.trim());assert.equal(typeof c.run,'function');let n=0;const result=await c.run((ok,msg)=>{assert.equal(typeof ok,'boolean');assert.ok(ok,msg);n++;});assert.equal(result,undefined,'skip/status return not allowed');assert.ok(n>0,'no checks '+c.name);checks+=n;}
fs.writeFileSync(receipt,JSON.stringify({group,cases:selected.length,checks}));
