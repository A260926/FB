import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
const run=args=>{const r=spawnSync(process.execPath,args,{stdio:'inherit',timeout:180000});assert.equal(r.status,0,'entry failed '+args.join(' '));};
const mode=process.argv[2]||'target';
if(mode==='baseline'){run(['task_support/baseline.mjs']);}else{
assert.equal(mode,'target');
for(const f of ['src/extras/SkinMotion.js','checks/skin-motion.target.mjs','examples/skin-motion.mjs'])assert.ok(fs.statSync(f).isFile()&&fs.statSync(f).size>0,'required file '+f);
run(['task_support/api-probe.mjs']);run(['task_support/run-cases.mjs']);
const out=fs.mkdtempSync(path.join(os.tmpdir(),'ogl-motion-example-'));run(['examples/skin-motion.mjs',out]);
const result=JSON.parse(fs.readFileSync(path.join(out,'motion.json')));assert.ok(result.frames?.length>=3);
for(const frame of result.frames){assert.ok(Number.isSafeInteger(frame.id));assert.ok(frame.views?.length>=2);for(const v of frame.views)assert.ok(Array.isArray(v.motion)&&v.motion.length>=2&&v.motion.length%2===0&&v.motion.every(Number.isFinite));}
run(['task_support/baseline.mjs']);console.log('SKIN_MOTION_TARGET_OK');}
