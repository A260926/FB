// Execution support only: compile the unmodified source in memory, with fixed offline packages.
const { registerHooks } = require('node:module');
const fs = require('node:fs');
const path = require('node:path');
const { pathToFileURL, fileURLToPath } = require('node:url');
const ts = require('./deps/typescript/lib/typescript.js');
const root = path.resolve(__dirname, '..');
const dependencies = {
  '@pdf-lib/standard-fonts': path.join(__dirname, 'deps/standard-fonts/lib/index.js'),
  '@pdf-lib/upng': path.join(__dirname, 'deps/upng/UPNG.js'),
  pako: path.join(__dirname, 'deps/pako/index.js'),
};
registerHooks({
  resolve(specifier, context, nextResolve) {
    if (dependencies[specifier]) return { url: pathToFileURL(dependencies[specifier]).href, shortCircuit: true };
    if (specifier.startsWith('src/') || (specifier.startsWith('.') && context.parentURL?.endsWith('.ts'))) {
      const base = specifier.startsWith('src/') ? path.resolve(root, specifier)
        : fileURLToPath(new URL(specifier, context.parentURL));
      const target = [base + '.ts', path.join(base, 'index.ts')].find(fs.existsSync);
      if (!target) throw new Error('Source module not found: ' + specifier);
      return { url: pathToFileURL(target).href, shortCircuit: true };
    }
    return nextResolve(specifier, context);
  },
  load(url, context, nextLoad) {
    if (url.startsWith('file:') && url.endsWith('.ts')) {
      const filename = fileURLToPath(url);
      const source = ts.transpileModule(fs.readFileSync(filename, 'utf8'), {
        fileName: filename,
        compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2020, esModuleInterop: true },
      }).outputText;
      return { format: 'commonjs', source, shortCircuit: true };
    }
    return nextLoad(url, context);
  },
});
module.exports = require('../src/index.ts');
