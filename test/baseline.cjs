'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs/promises');
const {withServer,post}=require('../task_support/http.cjs');
const {parts}=require('../fixtures/request.cjs');
exports.run=async function run() {
  await withServer({},async url=>{
    const result=await post(url,parts);
    assert.equal(result.status,200);assert.deepEqual(result.body.fields,{label:['summer']});
    assert.equal(result.body.files.asset.length,3);assert.deepEqual(result.body.skipped,[]);
    for(let i=0;i<3;i++) {const file=result.body.files.asset[i];assert.equal(file.originalFilename,parts[i+1].filename);assert.deepEqual(await fs.readFile(file.path),Buffer.from(parts[i+1].body));assert.equal(file.size,Buffer.from(parts[i+1].body).length);}
    console.log('BASELINE HTTP '+result.status+' fields='+Object.keys(result.body.fields).length+' files='+result.body.files.asset.length+' bytes='+result.body.files.asset.reduce((n,f)=>n+f.size,0)+' exact-content=true');
  });
};
if(require.main===module)exports.run().catch(e=>{console.error(e);process.exitCode=1;});
