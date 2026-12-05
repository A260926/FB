'use strict';
const fs = require('node:fs');
const path = require('node:path');
const ts = require('../vendor/typescript/typescript.js');
const root = path.resolve(__dirname, '..');
const out = path.join(root, '.build');
fs.rmSync(out, { recursive: true, force: true });
function compile(src, dest) {
  fs.mkdirSync(dest, { recursive: true });
  for (const ent of fs.readdirSync(src, { withFileTypes: true })) {
    const from = path.join(src, ent.name), to = path.join(dest, ent.name);
    if (ent.isDirectory()) compile(from, to);
    else if (ent.name.endsWith('.ts') && !ent.name.endsWith('.d.ts')) {
      const result = ts.transpileModule(fs.readFileSync(from, 'utf8'), {
        fileName: from, reportDiagnostics: true,
        compilerOptions: { target: ts.ScriptTarget.ES5, module: ts.ModuleKind.CommonJS, esModuleInterop: true }
      });
      const errors = (result.diagnostics || []).filter(d => d.category === ts.DiagnosticCategory.Error);
      if (errors.length) throw new Error(ts.formatDiagnosticsWithColorAndContext(errors, {
        getCurrentDirectory:()=>root, getCanonicalFileName:s=>s, getNewLine:()=> '\n'
      }));
      fs.writeFileSync(to.replace(/\.ts$/, '.js'), result.outputText);
    }
  }
}
compile(path.join(root,'src'), path.join(out,'src'));
console.log('production_build_ok');
