// Support runner, MIT. Always starts a fresh Node process.
import {spawnSync,fork} from 'node:child_process';
import {mkdtempSync,readFileSync,rmSync,existsSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join,resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
const root=fileURLToPath(new URL('../',import.meta.url));
process.chdir(root);
const cfg=JSON.parse(readFileSync('task_support/config.json','utf8'));
function execute(args){const p=spawnSync(process.execPath,args,{stdio:'inherit',cwd:root});if(p.error)throw p.error;if(p.status!==0)throw Error(`child exit ${p.status}`);}
const mode=process.argv[2];
if(!['baseline','target'].includes(mode))throw Error('expected baseline or target');
execute(['task_support/baseline.mjs']);
if(mode==='target'){
 if(!existsSync(cfg.target))throw Error('missing target '+cfg.target);
 const child=fork(resolve('task_support/worker.mjs'),[],{cwd:root,stdio:['ignore','inherit','inherit','ipc']});
 let proof=null;
 child.on('message',m=>{proof=m;});
 const status=await new Promise((done,reject)=>{child.on('error',reject);child.on('exit',(code,signal)=>done({code,signal}));});
 if(status.code!==0||status.signal||proof?.kind!=='completed'||!cfg.groups.every(g=>proof.counts[g]>0))throw Error('target did not complete all assertion groups');
 const dir=mkdtempSync(join(tmpdir(),cfg.label+'-'));
 try{
  const output=join(dir,'example.json');execute([cfg.example,output]);
  const data=JSON.parse(readFileSync(output,'utf8'));
  if(cfg.label==='TOPOLOGY'){
   for(const k of ['input','result'])if(!data[k]||!Array.isArray(data[k].positions)||data[k].positions.length<9||!data[k].positions.every(Number.isFinite)||!Array.isArray(data[k].uv)||!Array.isArray(data[k].loopVertexIds))throw Error('example missing geometry '+k);
  }else if(!Array.isArray(data.frames)||data.frames.length<3||!data.frames.every(f=>Array.isArray(f.draws)))throw Error('example missing actual frame draws');
 }finally{rmSync(dir,{recursive:true,force:true});}
 console.log(cfg.label+'_TARGET_OK');
}
