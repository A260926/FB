import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
const test=process.argv[2]||'checks/skin-motion.target.mjs';
const output=fs.mkdtempSync(path.join(os.tmpdir(),'ogl-cases-'));
for(const group of ['frame','binding','projection']){
const receipt=path.join(output,group+'.json');const p=spawnSync(process.execPath,['task_support/cases-worker.mjs',test,group,receipt],{stdio:'inherit',timeout:90000});
assert.equal(p.status,0,'test process failed '+group);assert.ok(fs.existsSync(receipt),'missing completion receipt '+group);const r=JSON.parse(fs.readFileSync(receipt));assert.equal(r.group,group);assert.ok(r.cases>0&&r.checks>0);console.log('GROUP_OK',group,r.checks);
}
