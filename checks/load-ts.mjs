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
    if (!url.endsWith('.ts')) return nextLoad(url, context);
    let source = readFileSync(new URL(url), 'utf8');
    // Both upstreams were written for TS/Babel import elision. Reproduce only
    // that erasure for imports whose targets contain declarations exclusively.
    source = source.replace(/\bimport\s+(?!type\b)([^;]*?)\s+from\s+(['"])([^'"]+)\2\s*;/g,
      (whole, clause, quote, specifier) => {
        if (!specifier.startsWith('.')) return whole;
        const target = sourceURL(specifier, url);
        return /(?:\/types\.ts|\.d\.ts)$/.test(target.pathname)
          ? `import type ${clause} from ${quote}${specifier}${quote};` : whole;
      });
    return { format: 'module', source: stripTypeScriptTypes(source, { mode: 'strip', sourceUrl: url }), shortCircuit: true };
  }
});
