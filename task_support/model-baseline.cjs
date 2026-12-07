const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');const root=path.resolve(__dirname,'..');
require('../vendor/ace/src/test/mockdom');
fs.mkdirSync(path.join(root,'output'),{recursive:true});fs.rmSync(path.join(root,'output/model-baseline.json'),{force:true});
let checks=0;const counts={};function check(group,actual,expected,message){assert.deepEqual(actual,expected,message);checks++;counts[group]=(counts[group]||0)+1;}
(async()=>{await require('../tests/baseline.cjs')(check);for(const g of ['shared','views','undo'])assert.ok(counts[g]>=2,'missing '+g);const result={checks,counts};fs.writeFileSync(path.join(root,'output/model-baseline.json'),JSON.stringify(result)+'\n');console.log('MODEL_BASELINE '+JSON.stringify(result));})().catch(e=>{console.error(e);process.exitCode=1;});
