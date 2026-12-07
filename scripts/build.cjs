'use strict';
const fs = require('node:fs');
const path = require('node:path');
const root = path.resolve(__dirname, '..');
function bundle() {
  const modules = [], ids = new Map();
  function visit(file) {
    file = require.resolve(file);
    if (ids.has(file)) return ids.get(file);
    const id = modules.length; ids.set(file, id); modules.push(null);
    const code = fs.readFileSync(file, 'utf8'), links = {};
    for (const match of code.matchAll(/require\(['"]([^'"]+)['"]\)/g)) {
      const name = match[1];
      const target = name.startsWith('.') ? path.resolve(path.dirname(file), name) : path.resolve(root, 'vendor', name);
      links[name] = visit(target);
    }
    modules[id] = `[function(require,module,exports){\n${code}\n},${JSON.stringify(links)}]`;
    return id;
  }
  const entry = visit(path.join(root, 'dragula.js'));
  return `(function(global){(function(m){var c={};function r(i){if(c[i])return c[i].exports;var x=c[i]={exports:{}};m[i][0](function(n){if(!(n in m[i][1]))throw Error(n);return r(m[i][1][n]);},x,x.exports);return x.exports;}window.dragula=r(${entry});})([${modules.join(',')}]);})(window);`;
}
module.exports = { bundle };
if (require.main === module) { const code = bundle(); new (require('node:vm').Script)(code); console.log('SOURCE_BUNDLE_OK bytes=' + Buffer.byteLength(code)); }
