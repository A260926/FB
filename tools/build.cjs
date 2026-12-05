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
        compilerOptions: { target: ts.ScriptTarget.ES2019, module: ts.ModuleKind.CommonJS, esModuleInterop: true }
      });
      const errors = (result.diagnostics || []).filter(d => d.category === ts.DiagnosticCategory.Error);
      if (errors.length) throw new Error(ts.formatDiagnosticsWithColorAndContext(errors, {
        getCurrentDirectory:()=>root, getCanonicalFileName:s=>s, getNewLine:()=> '\n'
      }));
      fs.writeFileSync(to.replace(/\.ts$/, '.js'), result.outputText);
    }
  }
}
const projects = ['router5', 'router5-transition-path', 'router5-plugin-browser'];
for (const p of projects) { compile(path.join(root, 'packages', p, 'modules'), path.join(out, 'node_modules', p)); fs.writeFileSync(path.join(out,'node_modules',p,'package.json'), JSON.stringify({main:'index.js'})); }
for (const p of ['route-node','path-parser','search-params','symbol-observable','tslib']) fs.cpSync(path.join(root,'vendor',p),path.join(out,'node_modules',p),{recursive:true});
console.log('production_build_ok');
