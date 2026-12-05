'use strict';
const fs = require('node:fs');
const {spawnSync} = require('node:child_process');
const path = require('node:path');
process.chdir(path.resolve(__dirname,'..'));
const target='test/snippet_instances.test.cjs';
if(!fs.existsSync(target) || fs.statSync(target).size===0) throw new Error('Missing regression entry: '+target);
const r=spawnSync(process.execPath,['--test','--test-reporter=tap',target],{encoding:'utf8',timeout:90000});
process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
if(r.error) throw r.error;
if(r.status!==0) process.exit(r.status||1);
const result = r.stdout.match(/^# tests (\d+)$/m), passed=r.stdout.match(/^# pass (\d+)$/m);
if(!result || !passed || Number(result[1])<6 || Number(passed[1])!==Number(result[1]) || !/^# skipped 0$/m.test(r.stdout) || !/^# todo 0$/m.test(r.stdout)) throw new Error('Expected at least six executed, passing regression cases');

require('./target-smoke.cjs');
