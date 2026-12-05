'use strict';
const fs = require('node:fs');
const path = require('node:path');
const ts = require('../vendor/typescript/typescript.js');
const root = path.resolve(__dirname, '..');
const output = path.join(root, '.task-build');
const packages = ['inferno', 'inferno-shared', 'inferno-vnode-flags'];
module.exports = function build() {
  fs.rmSync(output, {recursive: true, force: true});
  for (const name of packages) {
    const input = path.join(root, 'packages', name, 'src');
    function walk(folder) {
      for (const item of fs.readdirSync(folder, {withFileTypes: true})) {
        const source = path.join(folder, item.name);
        if (item.isDirectory()) walk(source);
        else if (item.name.endsWith('.ts') && !item.name.endsWith('.d.ts')) {
          const dest = path.join(output, name, path.relative(input, source)).replace(/\.ts$/, '.js');
          const result = ts.transpileModule(fs.readFileSync(source, 'utf8'), {
            fileName: source, reportDiagnostics: true,
            compilerOptions: {target: ts.ScriptTarget.ES2020, module: ts.ModuleKind.CommonJS}
          });
          if ((result.diagnostics || []).some(x => x.category === ts.DiagnosticCategory.Error)) throw Error('Cannot compile ' + source);
          let code = result.outputText;
          for (const imported of packages) {
            let relative = path.relative(path.dirname(dest), path.join(output, imported, 'index.js')).split(path.sep).join('/');
            if (!relative.startsWith('.')) relative = './' + relative;
            code = code.split(`require("${imported}")`).join(`require(${JSON.stringify(relative)})`);
          }
          fs.mkdirSync(path.dirname(dest), {recursive: true});
          fs.writeFileSync(dest, code);
        }
      }
    }
    walk(input);
  }
  return output;
};
