const {spawnSync} = require('node:child_process');
const path = require('node:path');
const root=path.resolve(__dirname,'..');
function run(args){const r=spawnSync(process.execPath,args,{cwd:root,stdio:'inherit'});if(r.status!==0)process.exit(r.status??1);}
run(['--test','task_support/baseline.test.cjs']);
if(process.argv[2]==='target')run(['--test','task_support/stable-layout.test.cjs']);
