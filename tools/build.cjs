const fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..'), modules={};
function add(id){if(modules[id])return;const p=path.join(root,'src/js',id+'.js');let code=fs.readFileSync(p,'utf8');modules[id]='';
code=code.replace(/import\s+([\w$]+)\s+from\s+['"]([^'"]+)['"];?/g,(_,name,dep)=>'var '+name+'=require('+JSON.stringify(dep)+');').replace(/import\s+['"][^'"]+['"];?/g,'').replace(/export default/g,'module.exports =');
modules[id]=code;for(const m of code.matchAll(/require\(['"]([^'"]+)['"]\)/g)){let dep=m[1];if(!['angular','angular-translate','jquery','lodash'].includes(dep))add(dep);}}
add('app');const ext={'angular':'angular','angular-translate':'angular','jquery':'jQuery','lodash':'_'};
let out='(function(){var modules={';for(const [id,code]of Object.entries(modules))out+=JSON.stringify(id)+':function(require,module,exports){\n'+code+'\n},';out+='},cache={};function require(id){var ext='+JSON.stringify(ext)+';if(ext[id])return window[ext[id]];if(cache[id])return cache[id].exports;var m=cache[id]={exports:{}};modules[id](require,m,m.exports);return m.exports;}require("app");})();';
fs.mkdirSync(path.join(root,'.task-build'),{recursive:true});fs.writeFileSync(path.join(root,'.task-build/app.js'),out);
let html=fs.readFileSync(path.join(root,'src/index-template.html'),'utf8').replace(/<link[^>]*fonts.googleapis[^>]*>/g,'').replace('</head>','<link rel="stylesheet" href="/vendor/app.css"></head>');
html=html.replace('</body>',['jquery','lodash','angular','angular-translate'].map(n=>'<script src="/vendor/'+n+'.min.js"></script>').join('')+'<script src="/app.js"></script></body>');fs.writeFileSync(path.join(root,'.task-build/index.html'),html);new (require('vm').Script)(out);console.log('BUILD_OK modules='+Object.keys(modules).length);
