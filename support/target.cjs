'use strict';
const fs=require('node:fs');
const {spawnSync}=require('node:child_process');
const test='test/redirect-decision.cjs';
if(!fs.existsSync(test))throw Error('Missing '+test);
if(fs.statSync(test).size===0)throw Error('Empty '+test);
const result=spawnSync(process.execPath,['--test','--test-reporter=tap',test],{encoding:'utf8',timeout:60000,maxBuffer:4*1024*1024});
process.stdout.write(result.stdout||'');process.stderr.write(result.stderr||'');
if(result.error)throw result.error;
if(result.status!==0)process.exit(result.status||1);
for(const marker of ['DECISION_RESPONSE_OK','DECISION_UPLOAD_OK','DECISION_TERMINAL_OK'])
  if(!result.stdout.includes(marker))throw Error('Missing completed assertion group '+marker);
if(!/# pass [1-9]\d*/.test(result.stdout))throw Error('No passing tests');
