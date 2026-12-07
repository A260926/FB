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
      source: stripTypeScriptTypes(stringEnums(readFileSync(fileURLToPath(url), 'utf8')), {mode:'strip', sourceUrl:url})};
    return next(url, context);
  }
});

// Node 26 erases types but no longer transforms enums. These upstream enums
// contain only literal strings; reject other forms instead of guessing.
function stringEnums(source) {
  return source.replace(/export enum (\w+)\s*\{([^}]+)\}/g, (_, name, body) => {
    const clean=body.replace(/\/\*[\s\S]*?\*\//g,'').trim();
    const members=clean.split(',').map(s=>s.trim()).filter(Boolean);
    if (!members.every(s=>/^\w+\s*=\s*"[^"\\]*"$/.test(s)))
      throw Error('Unsupported enum syntax: '+name);
    return 'export const '+name+' = {'+members.map(s=>s.replace('=',':')).join(',')+'};';
  });
}
