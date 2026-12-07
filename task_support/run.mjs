import {spawnSync} from 'node:child_process';import fs from 'node:fs';import path from 'node:path';import {fileURLToPath} from 'node:url';
process.chdir(path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..'));
const mode=process.argv[2];if(mode==='baseline'){await (await import('./baseline.mjs')).baseline();}
else if(mode==='target'){
 fs.rmSync('output',{recursive:true,force:true});
 for(const p of ['test/block-move.mjs','examples/block-move.mjs']){if(!fs.existsSync(p)||!fs.statSync(p).isFile()||!fs.readFileSync(p,'utf8').trim())throw Error('missing/empty '+p);}
 const run=spawnSync(process.execPath,['task_support/child.mjs'],{encoding:'utf8',timeout:90000});process.stdout.write(run.stdout||'');process.stderr.write(run.stderr||'');
 if(run.status!==0||run.signal||!/^CHECK_TARGET_COMPLETE$/m.test(run.stdout||'')||!fs.existsSync('output/block-move.json'))process.exit(1);
}else throw Error('use baseline or target');
