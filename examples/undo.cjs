'use strict';
// Starts the real Folio HTTP application, publishes a batch through the API,
// undoes it through POST /api/jobs/:id/undo, and writes the final summary to
// the path passed as the first argument.
const fs=require('node:fs');
const os=require('node:os');
const path=require('node:path');
const {createApplication}=require('../app/server');

const output=process.argv[2];
if(!output){console.error('usage: node examples/undo.cjs <output-path>');process.exit(1);}

const chapters=[
  {id:'alpha',title:'示例一',paragraphs:['撤回示例页面。']},
  {id:'beta',title:'示例二',paragraphs:['撤回示例页面。']},
];

(async()=>{
  const dir=fs.mkdtempSync(path.join(os.tmpdir(),'folio-example-'));
  const app=createApplication(path.join(dir,'state.json'));
  try{
    await new Promise((resolve,reject)=>{
      app.server.once('error',reject);
      app.server.listen(0,'127.0.0.1',resolve);
    });
    const base='http://127.0.0.1:'+app.server.address().port;
    const started=await fetch(base+'/api/jobs',{
      method:'POST',
      headers:{'content-type':'application/json'},
      body:JSON.stringify({chapters}),
    });
    if(!started.ok)throw new Error('publish failed '+started.status);
    const job=await started.json();
    await app.jobs.wait(job.id);

    const undone=await fetch(base+'/api/jobs/'+job.id+'/undo',{method:'POST',body:'{}'});
    if(!undone.ok)throw new Error('undo failed '+undone.status);
    const result=await undone.json();

    const docs=await (await fetch(base+'/api/documents')).json();
    const summary={state:result.state,published:result.published,pages:docs.length};
    fs.mkdirSync(path.dirname(output),{recursive:true});
    fs.writeFileSync(output,JSON.stringify(summary));
    console.log('FOLIO_EXAMPLE_UNDO_OK '+JSON.stringify(summary));
  }finally{
    await app.close();
    fs.rmSync(dir,{recursive:true,force:true});
  }
})().catch(error=>{console.error(error);process.exit(1);});
