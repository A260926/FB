import fs from 'node:fs';import path from 'node:path';import {spawnSync} from 'node:child_process';import {fileURLToPath} from 'node:url';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');const file=process.argv[2];
if(!file||!fs.existsSync(path.resolve(root,file)))throw Error('Required new test file missing: '+file);
const result=spawnSync(process.execPath,['--test','--test-reporter=tap',file],{cwd:root,encoding:'utf8'});process.stdout.write(result.stdout||'');process.stderr.write(result.stderr||'');
if(result.status!==0||!/^# tests [1-9]\d*$/m.test(result.stdout)||!/^# pass [1-9]\d*$/m.test(result.stdout)||!/^# skipped 0$/m.test(result.stdout))process.exit(1);
const baseline=spawnSync(process.execPath,['--test','tests/baseline.test.mjs'],{cwd:root,stdio:'inherit'});process.exit(baseline.status??1);
