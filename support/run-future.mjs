import fs from 'node:fs';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
const target=process.argv[2];
if(!target||!fs.existsSync(target)||fs.statSync(target).size<40)throw new Error('Missing or empty future test file');
const run=spawnSync(process.execPath,['--import',new URL('./register.mjs',import.meta.url).href,'--test','--test-reporter=tap',target],{encoding:'utf8',timeout:90000});
process.stdout.write(run.stdout||'');process.stderr.write(run.stderr||'');
const output=run.stdout||'';
const tests=Number(output.match(/^# tests (\d+)$/m)?.[1]||0);
const passed=Number(output.match(/^# pass (\d+)$/m)?.[1]||0);
// Node counts an empty test file itself as a passing file-level subtest.
const fileNames=new Set([target,path.resolve(target),path.basename(target)]);
const namedCases=[...output.matchAll(/^\s*# Subtest: (.+)$/gm)].filter(m=>!fileNames.has(m[1].trim()));
if(run.status!==0||run.signal||tests<1||passed<1||namedCases.length<1)throw new Error('Future tests did not execute and pass');
