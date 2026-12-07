const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process');
process.chdir(path.resolve(__dirname,'..'));
const mode=process.argv[2];
(async()=>{
if(mode==='baseline'){
 const r=cp.spawnSync(process.execPath,['task_support/baseline.cjs'],{stdio:'inherit'});
 if(r.status!==0)process.exit(r.status??1);
 await require('./browser.cjs')('task_support/browser-baseline.js',['demo','geometry','handle'],'LUMINO_BROWSER_BASELINE_OK');
}else{
 if(mode!=='target')throw Error('use baseline or target');
 const file='test/linked-split.browser.js';
 if(!fs.existsSync(file)||!fs.readFileSync(file,'utf8').trim())throw Error('missing nonempty '+file);
 await require('./browser.cjs')(file,['common_bounds','offset_drag','collapse_restore','lifecycle'],'LINKED_SPLIT_OK');
}

})().catch(e=>{console.error(e);process.exitCode=1;});
