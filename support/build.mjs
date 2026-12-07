import fs from 'node:fs';
import path from 'node:path';
import ts from '../vendor/npm/typescript/lib/typescript.js';
const root = path.resolve(import.meta.dirname, '..');
const output = path.join(root, '.build');
fs.rmSync(output, { recursive: true, force: true });
function walk(dir) {
  for (const ent of fs.readdirSync(dir, { withFileTypes: true })) {
    const file = path.join(dir, ent.name);
    if (ent.isDirectory()) walk(file);
    else if (file.endsWith('.ts') && !file.endsWith('.d.ts')) {
      const rel = path.relative(root, file).replace(/\.ts$/, '.js');
      const result = ts.transpileModule(fs.readFileSync(file, 'utf8'), { fileName: file, reportDiagnostics: true, compilerOptions: { module: ts.ModuleKind.ES2022, target: ts.ScriptTarget.ES2022, experimentalDecorators: true, useDefineForClassFields: false, sourceMap: false } });
      const errors = result.diagnostics?.filter(d => d.category === ts.DiagnosticCategory.Error) || [];
      if (errors.length) throw Error(ts.formatDiagnosticsWithColorAndContext(errors, { getCurrentDirectory: () => root, getCanonicalFileName: f => f, getNewLine: () => '\n' }));
      const dst = path.join(output, rel); fs.mkdirSync(path.dirname(dst), { recursive: true }); fs.writeFileSync(dst, result.outputText);
    }
  }
}
walk(path.join(root, 'src'));
console.log('PRODUCTION_TYPESCRIPT_TRANSPILED');
