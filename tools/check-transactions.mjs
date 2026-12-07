import {readFile,mkdir,rm} from 'node:fs/promises';import {spawnSync} from 'node:child_process';
await mkdir('reports',{recursive:true});await rm('reports/transactions.json',{force:true});
for(const file of ['src/transaction-history.js','tests/transactions.browser.js','examples/transaction-replay.js']){
 const text=await readFile(file,'utf8');if(text.trim().length<30)throw Error('MissingOrEmpty: '+file);
}
const run=spawnSync(process.execPath,['tools/browser.mjs','tests/transactions.html','transactions'],{stdio:'inherit',timeout:35000});if(run.error)throw run.error;if(run.status!==0)process.exit(1);
