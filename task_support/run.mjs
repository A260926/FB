import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
const mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw new Error('Use baseline or target');
const root=fileURLToPath(new URL('../',import.meta.url));
const run=spawnSync(process.execPath,['--no-warnings','--loader','./task_support/loader.mjs','./task_support/worker.mjs',mode],{cwd:root,stdio:'inherit',env:{...process.env,NODE_PATH:''}});
if(run.error)throw run.error;
process.exitCode=run.status===null?1:run.status;
