const fs = require('node:fs');
const path = require('node:path');
const babel = require('../vendor/babel/babel.min.js');
const root = path.resolve(__dirname, '..');
const output = path.join(root, '.task-build');
fs.rmSync(output, {recursive:true, force:true});
function visit(dir) {
  for (const entry of fs.readdirSync(path.join(root, dir), {withFileTypes:true})) {
    if (entry.name === '__tests__') continue;
    const rel = path.join(dir, entry.name);
    if (entry.isDirectory()) { visit(rel); continue; }
    if (!entry.name.endsWith('.js')) continue;
    const result = babel.transform(fs.readFileSync(path.join(root,rel),'utf8'), {
      filename:rel, presets:['flow'], plugins:['transform-modules-commonjs'], sourceMaps:false
    });
    const destination = path.join(output,rel.slice(4));
    fs.mkdirSync(path.dirname(destination),{recursive:true});
    fs.writeFileSync(destination,result.code);
  }
}
visit('src');
console.log('BUILD_OK upstream Flow source compiled offline');
