import fs from 'node:fs';
import {spawnSync} from 'node:child_process';
const mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw new Error('usage: node task_support/run.mjs baseline|target');
const base=spawnSync(process.execPath,['task_support/baseline.mjs'],{encoding:'utf8'});
process.stdout.write(base.stdout||'');process.stderr.write(base.stderr||'');
if(base.status!==0)process.exit(base.status||1);
if(mode==='target'){
 const file='test/sibling-selection.test.mjs';
 if(!fs.existsSync(file))throw new Error('missing required test '+file);
 const r=spawnSync(process.execPath,['--test','--test-reporter=tap',file],{encoding:'utf8'});
 process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
 if(r.status!==0)process.exit(r.status||1);
 if(!/# tests [1-9][0-9]*/.test(r.stdout)||!/# pass [1-9][0-9]*/.test(r.stdout)||!/# skipped 0/.test(r.stdout))throw new Error('target needs executed, passing, unskipped tests');
 for(const mark of ['SIBLING_SELECTION_OK','SIBLING_MAPPING_OK','SIBLING_HISTORY_OK'])if(!r.stdout.includes(mark))throw new Error('missing '+mark);
}
