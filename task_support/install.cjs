'use strict';
const fs=require('node:fs');
for(const name of ['asap','a-sync-waterfall']) {
  fs.mkdirSync('node_modules',{recursive:true});
  fs.rmSync('node_modules/'+name,{recursive:true,force:true});
  fs.cpSync('vendor/'+name,'node_modules/'+name,{recursive:true});
}
console.log('NUNJUCKS_LOCAL_DEPENDENCIES');
