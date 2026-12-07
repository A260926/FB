import { registerHooks, stripTypeScriptTypes } from 'node:module';
import { readFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
registerHooks({
  resolve(specifier, context, next) {
    if (specifier.startsWith('.') && context.parentURL) {
      const url = new URL(specifier, context.parentURL);
      if (!/\.[a-z]+$/i.test(url.pathname) && existsSync(fileURLToPath(url) + '.ts'))
        return {url: url.href + '.ts', shortCircuit: true};
    }
    return next(specifier, context);
  },
  load(url, context, next) {
    if (url.endsWith('.ts')) return {format: 'module', shortCircuit: true,
      source: stripTypeScriptTypes(typeImports(readFileSync(fileURLToPath(url), 'utf8')), {mode:'strip', sourceUrl:url})};
    return next(url, context);
  }
});

// The fixed upstream types.ts exports types only. Its legacy non-type import
// spelling needs an explicit marker for Node's syntax-only eraser.
function typeImports(source) {
  return source.replace(/import\s+\{([^}]+)\}(\s+from\s+["'][^"']*\/types["'];?)/g, 'import type {$1}$2');
}
