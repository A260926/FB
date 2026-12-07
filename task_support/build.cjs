const fs = require('node:fs');
const path = require('node:path');
const ts = require('../vendor/typescript/lib/typescript.js');
const root = path.resolve(__dirname, '..');
const src = path.join(root, 'machine/src');
const out = path.join(root, '.baseline-build');
fs.rmSync(out, { recursive: true, force: true });
fs.mkdirSync(out, { recursive: true });
fs.writeFileSync(path.join(out, 'package.json'), '{"type":"commonjs"}\n');
let count = 0;
function walk(dir) {
  for (const ent of fs.readdirSync(dir, { withFileTypes: true })) {
    const file = path.join(dir, ent.name);
    if (ent.isDirectory()) walk(file);
    else if (ent.name.endsWith('.ts') && !ent.name.endsWith('.spec.ts') && !ent.name.endsWith('.d.ts')) {
      const dest = path.join(out, path.relative(src, file)).replace(/\.ts$/, '.js');
      const result = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
        fileName: file,
        compilerOptions: { target: ts.ScriptTarget.ES2020, module: ts.ModuleKind.CommonJS },
        reportDiagnostics: true
      });
      const errors = (result.diagnostics || []).filter(d => d.category === ts.DiagnosticCategory.Error);
      if (errors.length) throw new Error(ts.formatDiagnosticsWithColorAndContext(errors, {
        getCurrentDirectory: () => root, getCanonicalFileName: x => x, getNewLine: () => '\n'
      }));
      fs.mkdirSync(path.dirname(dest), { recursive: true });
      fs.writeFileSync(dest, result.outputText);
      count++;
    }
  }
}
walk(src);
fs.mkdirSync(path.join(out, 'node_modules'), { recursive: true });
for (const name of ['xstate', 'sequential-workflow-model']) {
  fs.symlinkSync(path.join('..', '..', 'vendor', name), path.join(out, 'node_modules', name), 'dir');
}
console.log(`BUILD_OK production_modules=${count} compiler=4.9.5 xstate=4.38.3`);
