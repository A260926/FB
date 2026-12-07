import fs from 'node:fs';
import {spawnSync} from 'node:child_process';
const test='test/managed-contract.js';
if(!fs.existsSync(test)) throw Error('Missing '+test);
if(fs.statSync(test).size===0) throw Error('Empty '+test);
const r=spawnSync(process.execPath,['support/browser.mjs',test,'CHECK_MANAGED_OK'],{stdio:'inherit'});
if(r.error) throw r.error;
if(r.status!==0) process.exit(r.status||1);
