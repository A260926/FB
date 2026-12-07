import { createRequire } from 'node:module';
import { pathToFileURL } from 'node:url';
const require=createRequire(new URL('../vendor/package.json',import.meta.url));
export async function resolve(specifier,context,nextResolve) {
  if(specifier.startsWith('lib0/')||specifier==='lib0'||specifier==='isomorphic.js')
    return {url:pathToFileURL(require.resolve(specifier)).href,shortCircuit:true};
  return nextResolve(specifier,context);
}
