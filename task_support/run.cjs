const {fork}=require('node:child_process');
const path=require('node:path');
const crypto=require('node:crypto');
const groups=['normal','drag','inertia','wrap','rtl','grouping'];
const target='test/live-resize.cjs';
const mode=process.argv[2];
if(!['baseline','target'].includes(mode)){console.error('use baseline or target');process.exitCode=2;}
else {
 const nonce=crypto.randomBytes(24).toString('hex');let result;
 const child=fork(path.join(__dirname,'worker.cjs'),[mode,nonce,target,JSON.stringify(groups)],{cwd:path.join(__dirname,'..'),stdio:['ignore','inherit','inherit','ipc']});
 const timer=setTimeout(()=>{child.kill();},15000);
 child.on('message',m=>{if(m?.nonce===nonce&&m?.ok===true)result=m;});
 child.on('exit',code=>{clearTimeout(timer);if(code!==0||!result){console.error('RUN_FAILED');process.exitCode=1;}else console.log(mode==='baseline'?'RUN_BASELINE_OK':'RUN_TARGET_OK',JSON.stringify(result.groups));});
}
