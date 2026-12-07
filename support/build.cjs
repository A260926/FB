// Offline transpilation and CommonJS packaging; all algorithms remain in src/.
const fs = require('node:fs');
const path = require('node:path');
const ts = require('../vendor/typescript/typescript.js');
module.exports = function build(root, output) {
  const modules = new Map();
  function collect(rel) {
    rel = rel.replaceAll('\\', '/');
    if (modules.has(rel)) return;
    modules.set(rel, '');
    const source = fs.readFileSync(path.join(root, rel), 'utf8');
    const code = ts.transpileModule(source, {compilerOptions:{module:ts.ModuleKind.CommonJS,target:ts.ScriptTarget.ES2018,esModuleInterop:true}}).outputText;
    const links = {};
    for (const match of code.matchAll(/require\("([^"]+)"\)/g)) {
      const name=match[1];
      if (!name.startsWith('.')) throw Error('Unsupported external import: '+name);
      const base=path.posix.normalize(path.posix.join(path.posix.dirname(rel),name));
      const target=[base+'.ts',base+'/index.ts'].find(p=>fs.existsSync(path.join(root,p)));
      if (!target) throw Error('Missing import '+name+' in '+rel);
      links[name]=target;collect(target);
    }
    modules.set(rel, `[function(require,module,exports){\n${code}\n},${JSON.stringify(links)}]`);
  }
  collect('src/index.ts');collect('src/plugins/rangePlugin.ts');
  const table=[...modules].map(([id,code])=>JSON.stringify(id)+':'+code).join(',\n');
  fs.writeFileSync(output,`(function(){const modules={${table}};const cache={};function load(id){if(cache[id])return cache[id].exports;const m=cache[id]={exports:{}};const [f,links]=modules[id];f(name=>load(links[name]),m,m.exports);return m.exports;}window.flatpickr=load('src/index.ts').default;window.rangePlugin=load('src/plugins/rangePlugin.ts').default;})();`);
  return modules.size;
};
