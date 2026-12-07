const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const ts = require('./vendor/typescript/lib/typescript.js');
const root = path.resolve(__dirname, '..');
const sources = fs.readdirSync(path.join(root, 'src')).filter(name => name.endsWith('.ts'));
assert.ok(sources.length >= 10, 'production TypeScript source is missing');
assert.equal(ts.version, '5.7.3');

// ESM output can also be served directly to a browser. Only module filenames
// change: no behavior or application code is supplied by this build scaffold.
function explicitExtensions(context) {
  return function visit(node) {
    if (ts.isImportDeclaration(node) && ts.isStringLiteral(node.moduleSpecifier)
        && node.moduleSpecifier.text.startsWith('.')) {
      return ts.factory.updateImportDeclaration(node, node.modifiers, node.importClause,
        ts.factory.createStringLiteral(node.moduleSpecifier.text + '.js'), node.attributes);
    }
    if (ts.isExportDeclaration(node) && node.moduleSpecifier && ts.isStringLiteral(node.moduleSpecifier)
        && node.moduleSpecifier.text.startsWith('.')) {
      return ts.factory.updateExportDeclaration(node, node.modifiers, node.isTypeOnly, node.exportClause,
        ts.factory.createStringLiteral(node.moduleSpecifier.text + '.js'), node.attributes);
    }
    return ts.visitEachChild(node, visit, context);
  };
}

for (const [folder, moduleKind] of [['cjs', ts.ModuleKind.CommonJS], ['esm', ts.ModuleKind.ES2022]]) {
  const output = path.join(root, 'support-build', folder);
  fs.mkdirSync(output, { recursive: true });
  fs.writeFileSync(path.join(output, 'package.json'), JSON.stringify({ type: folder === 'cjs' ? 'commonjs' : 'module' }));
  for (const filename of sources) {
    const result = ts.transpileModule(fs.readFileSync(path.join(root, 'src', filename), 'utf8'), {
      fileName: filename, reportDiagnostics: true,
      compilerOptions: { target: ts.ScriptTarget.ES2022, module: moduleKind },
      transformers: folder === 'esm' ? { before: [explicitExtensions] } : undefined,
    });
    const errors = (result.diagnostics || []).filter(d => d.category === ts.DiagnosticCategory.Error);
    assert.deepEqual(errors, [], 'transpilation failed: ' + filename);
    fs.writeFileSync(path.join(output, filename.replace(/\.ts$/, '.js')), result.outputText);
  }
}
console.log('BASELINE built production TypeScript with offline TypeScript 5.7.3: ' + sources.length + ' modules per format');
