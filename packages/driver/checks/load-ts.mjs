// Dependency-free execution scaffold; production files remain unchanged.
import { registerHooks, stripTypeScriptTypes } from 'node:module';
import { readFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
function sourceURL(specifier, parentURL) {
  const url = new URL(specifier, parentURL);
  for (const suffix of ['', '.ts', '.js', '/index.ts', '.d.ts']) {
    const candidate = new URL(url.href + suffix);
    if (existsSync(fileURLToPath(candidate)) && !candidate.pathname.endsWith('/')) return candidate;
  }
  return url;
}
registerHooks({
  resolve(specifier, context, nextResolve) {
    if (specifier.startsWith('.') && context.parentURL?.startsWith('file:')) {
      const url = sourceURL(specifier, context.parentURL);
      if (url.pathname.endsWith('.ts')) return { url: url.href, shortCircuit: true };
    }
    return nextResolve(specifier, context);
  },
  load(url, context, nextLoad) {
    if (url.endsWith('.css')) return { format: 'module', source: 'export {};', shortCircuit: true };
    if (!url.endsWith('.ts')) return nextLoad(url, context);
    let source = readFileSync(new URL(url), 'utf8');
    // Reproduce compiler elision for declaration-only imported bindings.
    // Preserve all runtime imports and production statements.
    source = source.replace(/\bimport\s+(?!type\b)([^;]*?)\s+from\s+(['"])([^'"]+)\2\s*;/g,
      (whole, clause, quote, specifier) => {
        if (!specifier.startsWith('.')) return whole;
        const target = sourceURL(specifier, url);
        if (/\.d\.ts$/.test(target.pathname)) return `import type ${clause} from ${quote}${specifier}${quote};`;
        if (!target.pathname.endsWith('.ts')) return whole;
        const declaration = readFileSync(target, 'utf8');
        const types = new Set([...declaration.matchAll(/export\s+(?:type|interface)\s+(\w+)/g)].map(m => m[1]));
        for (const match of declaration.matchAll(/export\s+type\s*\{([^}]+)\}/g)) {
          for (const name of match[1].split(',')) types.add(name.trim().split(/\s+as\s+/).pop());
        }
        const replaced = clause.replace(/\{([^}]+)\}/g, (_, list) => '{' + list.split(',').map(item => {
          const name = item.trim().split(/\s+as\s+/)[0];
          return types.has(name) ? ' type ' + item.trim() : item;
        }).join(',') + '}');
        return `import ${replaced} from ${quote}${specifier}${quote};`;
      });
    return { format: 'module', source: stripTypeScriptTypes(source, { mode: 'strip', sourceUrl: url }), shortCircuit: true };
  }
});
