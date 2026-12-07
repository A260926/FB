const fs = require('node:fs');
const path = require('node:path');
const ts = require('../vendor/typescript/typescript.js');
const root = path.resolve(__dirname, '..');
const source = path.join(root, 'src');
const out = path.join(root, '.build');
fs.mkdirSync(out, { recursive: true });
let count = 0;
function walk(dir) {
  for (const item of fs.readdirSync(dir, { withFileTypes: true })) {
    const file = path.join(dir, item.name);
    if (item.isDirectory()) { walk(file); continue; }
    if (!file.endsWith('.ts') || file.includes('.test.')) continue;
    const relative = path.relative(source, file).replace(/\.ts$/, '.js');
    const result = ts.transpileModule(fs.readFileSync(file, 'utf8'), {
      fileName: file,
      compilerOptions: { target: ts.ScriptTarget.ES2020, module: ts.ModuleKind.CommonJS, esModuleInterop: true },
      reportDiagnostics: true,
    });
    const errors = (result.diagnostics || []).filter(d => d.category === ts.DiagnosticCategory.Error);
    if (errors.length) throw new Error(ts.formatDiagnosticsWithColorAndContext(errors, {
      getCurrentDirectory: () => root, getCanonicalFileName: x => x, getNewLine: () => '\n'
    }));
    const destination = path.join(out, relative);
    fs.mkdirSync(path.dirname(destination), { recursive: true });
    fs.writeFileSync(destination, result.outputText);
    count++;
  }
}
walk(source);
console.log(`BUILD final-form production modules=${count}; TypeScript 5.8.3 offline`);
