import fs from 'node:fs';import {spawnSync} from 'node:child_process';import path from 'node:path';
const mode=process.argv[2]||'baseline';if(!['baseline','target'].includes(mode))throw Error('mode');
process.chdir(path.resolve(import.meta.dirname,'..'));
fs.rmSync('out',{recursive:true,force:true});fs.mkdirSync('out');
const env={...process.env,GOENV:'off',GOFLAGS:'-mod=vendor',GOPROXY:'off',GOSUMDB:'off',TERMBOX_INHERITED_TTY:'1',TERMINFO:path.resolve('out/no-host-terminfo'),GOCACHE:process.env.GOCACHE||path.resolve('out/go-cache')};
function run(cmd,args){const r=spawnSync(cmd,args,{env,encoding:'utf8',timeout:120000,maxBuffer:8e6});const key=fs.readdirSync('out').filter(f=>f.endsWith('.log')).length;fs.writeFileSync('out/'+key+'.log',(r.stdout||'')+(r.stderr||''));if(r.error||r.status!==0)throw Error(cmd+' failed '+r.status+' '+(r.error||r.stdout+r.stderr));return r.stdout;}
function nonempty(file){if(!fs.existsSync(file)||fs.statSync(file).size===0)throw Error('missing or empty: '+file);}
const groups=['TestGraphemeOwnership','TestGraphemeCompatibility','TestGraphemeLifecycle'];
try{
 if(mode==='target'){
  for(const f of ['grapheme.go','grapheme_task_test.go','examples/grapheme/main.go'])nonempty(f);
  fs.copyFileSync('task_support/consumer.go.in','zz_task_consumer_test.go');
 }
 run('cc',['-Wall','-Wextra','-O2','tools/pty.c','-o','out/pty',...(process.platform==='linux'?['-lutil']:[])]);
 run('go',['test','-count=1',...(mode==='target'?['-run','^TestTerminfoTerms$']:[]),'./...']);
 run('go',['build','-o','out/baseline','./cmd/baseline']);
 run('./out/pty',['out/baseline.tty','./out/baseline']);
 const b=fs.readFileSync('out/baseline.tty','utf8');
 if(!b.includes('BASELINE_OK people=3 assertions=7 state=busy')||!b.includes('陈')||!b.includes('Operations desk'))throw Error('baseline production output missing');
 if(mode==='target'){
  run('go',['test','-c','-o','out/check.test','.']);
  run('./out/pty',['out/target.tty','./out/check.test','-test.v','-test.count=1','-test.run=^(TestProductionGrapheme|'+groups.join('|')+')$']);
  const tty=fs.readFileSync('out/target.tty','utf8').replaceAll('\r','');
  for(const g of groups){if(!tty.includes('=== RUN   '+g)||!new RegExp('--- PASS: '+g+' ').test(tty)||!new RegExp('TASK_GROUP_DONE '+g+' checks=[1-9][0-9]*').test(tty))throw Error('empty or incomplete group '+g);}
  if(/--- (SKIP|FAIL):/.test(tty)||!tty.includes('PRODUCTION_GRAPHEME_DONE'))throw Error('skipped or failed target');
  const segment=(a,z)=>{const start=tty.indexOf('\x1b]777;'+a+'\x07');const end=tty.indexOf('\x1b]777;'+z+'\x07',start+1);if(start<0||end<0)throw Error('missing stage '+a);return tty.slice(start+('\x1b]777;'+a+'\x07').length,end);};
  if(!segment('first','second').includes('e\u0301')||!segment('first','second').includes('👩‍💻'))throw Error('missing complete cluster in production Flush');
  if(segment('second','replace')!=='')throw Error('unchanged Flush wrote bytes');
  if(!segment('replace','finish').includes('e\u0300'))throw Error('same leading rune update lost');
  run('go',['build','-o','out/example','./examples/grapheme']);
  run('./out/pty',['out/example.tty','./out/example']);
  const ex=fs.readFileSync('out/example.tty','utf8');if(!ex.includes('GRAPHEME_EXAMPLE_OK')||!ex.includes('👩‍💻'))throw Error('example did not exercise new renderer');
 }
 const report={mode,passed:true,baseline:{people:3,assertions:7,state:'busy'},groups:mode==='target'?groups:[],ptyBytes:fs.statSync('out/baseline.tty').size};
 fs.writeFileSync('out/report.json',JSON.stringify(report,null,2));console.log('PASS '+mode+' people=3 assertions=7 state=busy');
}finally{fs.rmSync('zz_task_consumer_test.go',{force:true});}
