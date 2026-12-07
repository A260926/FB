const fs=require('node:fs');
const packages=JSON.parse(fs.readFileSync('vendor/ORIGINS.json','utf8'));
fs.mkdirSync('node_modules',{recursive:true});
for(const p of packages)fs.cpSync('vendor/'+p.name,'node_modules/'+p.name,{recursive:true});
console.log('LOCAL_DEPENDENCIES_READY');
