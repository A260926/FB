import fs from 'node:fs';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {run as baseline} from '../test/baseline.mjs';
const mode=process.argv[2]||'baseline';assert(['baseline','target'].includes(mode));
if(mode==='target')for(const p of ['test/content-length.integration.mjs','examples/length-replay.mjs'])assert(fs.existsSync(p),'Required file missing: '+p);
let count=0;const check=(value,message)=>{assert(value,message);count++;};
await baseline({check});console.log('BASELINE_HTTP_AND_BACKPRESSURE',count);
if(mode==='target'){
 const t=await import(pathToFileURL(process.cwd()+'/test/content-length.integration.mjs'));
 assert.equal(typeof t.run,'function');const old=count;await t.run({check});assert(count>old,'No integration assertions');
 const d=await import(pathToFileURL(process.cwd()+'/examples/length-replay.mjs'));assert.equal(typeof d.run,'function');
 const events=await d.run({check});assert(Array.isArray(events)&&events.length>0);console.log('CONTENT_LENGTH_TARGET_AND_DEMO',count,events.length);
}
