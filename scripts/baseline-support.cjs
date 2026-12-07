'use strict';
const path=require('node:path'),{spawnSync}=require('node:child_process');
for(const name of ['baseline.cjs','host-baseline.cjs']){const result=spawnSync(process.execPath,[path.join(__dirname,name)],{stdio:'inherit',env:process.env});if(result.error)throw result.error;if(result.status!==0)process.exit(result.status||1);}
