'use strict';
const fs = require('node:fs');
const path = require('node:path');
const ts = require('../vendor/typescript/typescript.js');
const root = path.resolve(__dirname, '..');
const output = path.join(root, '.task-build');
module.exports = function build() {
  fs.rmSync(output, {recursive: true, force: true});
  function walk(folder) {
    for (const item of fs.readdirSync(folder, {withFileTypes: true})) {
      const source = path.join(folder, item.name);
      if (item.isDirectory()) walk(source);
      else if (item.name.endsWith('.ts') && !item.name.endsWith('.d.ts')) {
        const dest = path.join(output, path.relative(path.join(root, 'src'), source)).replace(/\.ts$/, '.js');
        const result = ts.transpileModule(fs.readFileSync(source, 'utf8'), {
          fileName: source,
          reportDiagnostics: true,
          compilerOptions: {target: ts.ScriptTarget.ES2020, module: ts.ModuleKind.CommonJS}
        });
        const errors = (result.diagnostics || []).filter(x => x.category === ts.DiagnosticCategory.Error);
        if (errors.length) throw Error(ts.formatDiagnosticsWithColorAndContext(errors, {
          getCurrentDirectory: () => root, getCanonicalFileName: x => x, getNewLine: () => '\n'
        }));
        fs.mkdirSync(path.dirname(dest), {recursive: true});
        fs.writeFileSync(dest, result.outputText);
      }
    }
  }
  walk(path.join(root, 'src'));
  return output;
};
