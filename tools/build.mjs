import { readFile, writeFile, mkdir } from 'node:fs/promises';
import path from 'node:path';
import ts from '../vendor/typescript.cjs';
export const root = path.resolve(import.meta.dirname, '..');
export async function build(destination) {
  await mkdir(destination, { recursive: true });
  for (const name of ['notyf', 'notyf.models', 'notyf.options', 'notyf.view']) {
    const source = await readFile(path.join(root, 'src', `${name}.ts`), 'utf8');
    const result = ts.transpileModule(source, {
      fileName: `${name}.ts`, reportDiagnostics: true,
      compilerOptions: { target: ts.ScriptTarget.ES2020, module: ts.ModuleKind.ES2020 },
    });
    const errors = result.diagnostics?.filter(d => d.category === ts.DiagnosticCategory.Error) || [];
    if (errors.length) throw new Error(ts.formatDiagnosticsWithColorAndContext(errors, {
      getCanonicalFileName: n => n, getCurrentDirectory: () => root, getNewLine: () => '\n',
    }));
    const output = result.outputText.replace(/(from\s+['"])(\.\/[^'"]+)(['"])/g, (_, a, b, c) => `${a}${b}.js${c}`);
    await writeFile(path.join(destination, `${name}.js`), output);
  }
}
