import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
export function build() {
  const modules = [], ids = new Map();
  function resolve(name, parent) {
    let candidate = name.startsWith('.') ? path.resolve(path.dirname(parent), name) : path.join(root, 'vendor', name);
    if (!candidate.startsWith(root + path.sep)) throw Error('Outside source tree');
    if (fs.existsSync(candidate) && fs.statSync(candidate).isDirectory()) {
      const pkg = JSON.parse(fs.readFileSync(path.join(candidate, 'package.json')));
      candidate = path.join(candidate, pkg.main || 'index.js');
    }
    if (!fs.existsSync(candidate) && fs.existsSync(candidate + '.js')) candidate += '.js';
    if (!fs.statSync(candidate).isFile()) throw Error('Missing module ' + candidate);
    return candidate;
  }
  function visit(file) {
    if (ids.has(file)) return ids.get(file);
    const id = modules.length; ids.set(file, id); modules.push(null);
    const code = fs.readFileSync(file, 'utf8'), deps = {};
    for (const match of code.matchAll(/\brequire\(\s*['"]([^'"]+)['"]\s*\)/g)) deps[match[1]] = visit(resolve(match[1], file));
    modules[id] = { id, file: path.relative(root, file), code, deps };
    return id;
  }
  const entry = visit(path.join(root, 'index.js'));
  const entries = modules.map(m => `${m.id}:[function(require,module,exports){\n${m.code}\n},${JSON.stringify(m.deps)}]`).join(',\n');
  const bundle = `(function(){'use strict';const mods={${entries}},cache={};function load(id){if(cache[id])return cache[id].exports;const m=cache[id]={exports:{}};const row=mods[id];if(!row)throw Error('Unknown module '+id);row[0](name=>{if(!(name in row[1]))throw Error('Unresolved '+name);return load(row[1][name]);},m,m.exports);return m.exports;}window.panzoom=load(${entry});})();\n`;
  fs.mkdirSync(path.join(root, 'output'), { recursive: true });
  fs.writeFileSync(path.join(root, 'output/panzoom.js'), bundle);
  fs.writeFileSync(path.join(root, 'output/modules.json'), JSON.stringify(modules.map(({file,deps}) => ({file,deps})), null, 2));
  return modules.length;
}
if (process.argv[1] === fileURLToPath(import.meta.url)) console.log('BUNDLED_MODULES', build());
