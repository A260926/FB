const fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..');
const config=JSON.parse(fs.readFileSync(path.join(__dirname,'bundle-config.json')));
const modules={},seen=new Set();
function add(file){if(seen.has(file))return;seen.add(file);const text=fs.readFileSync(path.join(root,file),'utf8');const deps=config.dependencies[file];if(!deps)throw Error('No dependency declaration: '+file);
for(const p of Object.values(deps)){if(!p.startsWith('vendor/'))throw Error('dependency escapes vendor');add(p);}
modules[file]={text,deps};}
for(const file of Object.values(config.exports))add(file);
const definitions=Object.entries(modules).map(([id,m])=>JSON.stringify(id)+':[function(require,module,exports){\n'+m.text+'\n},'+JSON.stringify(m.deps)+']').join(',\n');
const output='(()=>{const defs={'+definitions+'},cache={};function load(id){if(cache[id])return cache[id].exports;const d=defs[id];if(!d)throw Error("Missing module "+id);const m=cache[id]={exports:{}};d[0](n=>load(d[1][n]),m,m.exports);return m.exports;}globalThis['+JSON.stringify(config.global)+']={'+Object.entries(config.exports).map(([name,file])=>JSON.stringify(name)+':load('+JSON.stringify(file)+')').join(',')+'};})();';
fs.mkdirSync(path.join(root,'dist'),{recursive:true});fs.writeFileSync(path.join(root,'dist/vendor.js'),output);
console.log('BUNDLE modules='+seen.size);
