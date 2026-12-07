'use strict';
const fs=require('node:fs'),path=require('node:path'),{spawnSync}=require('node:child_process'),a=require('node:assert/strict');process.chdir(path.join(__dirname,'..'));
function run(args){const r=spawnSync(process.execPath,args,{encoding:'utf8',timeout:60000});process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');if(r.error)throw r.error;if(r.status!==0)throw new Error('child failed '+r.status);return r.stdout}
run(['test/baseline.cjs']);if(process.argv[2]==='target'){
 a.ok(fs.statSync('test/multipart.test.cjs').size>0,'add multipart regression');const output=run(['--test','--test-timeout=20000','--test-reporter=tap','test/multipart.contract.test.cjs','task_support/multipart-regression.cjs']);const count=require('./check-tap.cjs')(output,6,['multipart regression']);
 fs.rmSync('out',{recursive:true,force:true});run(['examples/download.cjs']);const result=JSON.parse(fs.readFileSync('out/download.json'));a.equal(result.status,206);a.equal(result.length,result.declared);a.deepEqual(result.pieces,['45','cd']);a.equal(result.normal,21);a.equal(fs.statSync('out/multipart.bin').size,result.length);console.log('TARGET multipart tests='+count+' fresh-demo=ok');
}
