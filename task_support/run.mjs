import fs from 'node:fs';import os from 'node:os';import path from 'node:path';import assert from 'node:assert/strict';import {spawnSync} from 'node:child_process';
const run=args=>{const p=spawnSync(process.execPath,['--import','./task_support/register.mjs',...args],{stdio:'inherit',timeout:180000});assert.equal(p.status,0,'entry failed '+args.join(' '));};
const mode=process.argv[2]||'target';
if(mode==='baseline'){run(['task_support/generate-glsl.mjs']);run(['task_support/baseline.mjs']);}else{
assert.equal(mode,'target');
for(const f of ['src/SkinPaletteCodec.js','src/shader/source/skin_palette_codec.glsl','test/skin-codec.target.mjs','example/skin-codec.mjs'])assert.ok(fs.statSync(f).isFile()&&fs.statSync(f).size>0,'required file '+f);
run(['task_support/generate-glsl.mjs']);run(['task_support/api-probe.mjs']);run(['task_support/run-cases.mjs']);
run(['task_support/check-example.mjs']);
run(['task_support/normal-baseline.mjs']);console.log('SKIN_CODEC_TARGET_OK');}
