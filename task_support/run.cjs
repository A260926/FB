const fs=require('node:fs'),path=require('node:path'),{spawnSync}=require('node:child_process');
const mode=process.argv[2];if(!['baseline','target'].includes(mode))throw new Error('Use baseline or target');
const root=path.resolve(__dirname,'..');
const child=spawnSync(process.execPath,['task_support/worker.cjs',mode],{cwd:root,stdio:'inherit',env:{...process.env,NODE_PATH:'',WS_NO_BUFFER_UTIL:'1',WS_NO_UTF_8_VALIDATE:'1'}});
if(child.error)throw child.error;process.exitCode=child.status===null?1:child.status;
