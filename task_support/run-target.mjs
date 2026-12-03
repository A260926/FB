import fs from 'node:fs';
import path from 'node:path';
import {spawnSync} from 'node:child_process';
const root=path.resolve(import.meta.dirname,'..');
const file=path.join(root,'task_support/feature.test.ts');
if(!fs.existsSync(file)){console.error('Missing task_support/feature.test.ts');process.exit(2);}
const prepared=spawnSync(process.execPath,['task_support/prepare.mjs'],{cwd:root,encoding:'utf8'});
process.stdout.write(prepared.stdout||'');process.stderr.write(prepared.stderr||'');
if(prepared.status!==0)process.exit(prepared.status||1);
const result=spawnSync('bun',['--no-install','test','task_support/feature.test.ts'],{cwd:root,encoding:'utf8',env:{...process.env,NO_COLOR:'1',FORCE_COLOR:'0'}});
const text=(result.stdout||'')+(result.stderr||'');process.stdout.write(text);
if(result.status!==0)process.exit(result.status||1);
const passed=text.match(/(?:^|\n)\s*([0-9]+) pass(?:\s|$)/);
const failed=text.match(/(?:^|\n)\s*([0-9]+) fail(?:\s|$)/);
if(!passed||Number(passed[1])<1||!failed||Number(failed[1])!==0){console.error('Target must execute at least one passing test with zero failures');process.exit(3);}
