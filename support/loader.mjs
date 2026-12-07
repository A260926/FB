import { existsSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
const root = new URL('../', import.meta.url);
const aliases = {'preact':'src/index.js','preact/hooks':'hooks/src/index.js','preact/test-utils':'test-utils/src/index.js'};
export async function resolve(specifier, context, nextResolve) {
  if (aliases[specifier]) return {url:new URL(aliases[specifier],root).href,shortCircuit:true};
  if (specifier.startsWith('.') && context.parentURL?.startsWith(root.href)) {
    const url = new URL(specifier,context.parentURL);
    for (const suffix of ['','.js','/index.js']) {
      const candidate = new URL(url.href+suffix);
      if (existsSync(fileURLToPath(candidate)) && /\.m?js$/.test(candidate.pathname)) {
        return {url:candidate.href,shortCircuit:true};
      }
    }
  }
  return nextResolve(specifier,context);
}
export async function load(url,context,nextLoad) {
  if (url.startsWith(root.href) && url.endsWith('.js')) {
    return {format:'module',source:readFileSync(fileURLToPath(url),'utf8'),shortCircuit:true};
  }
  return nextLoad(url,context);
}
