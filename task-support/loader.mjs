import { pathToFileURL } from 'node:url';
import { resolve as resolvePath } from 'node:path';
export async function resolveHook(specifier, context, nextResolve) {
  if (specifier==='preact' || specifier.startsWith('preact/') || specifier==='jsdom') {
    return nextResolve(specifier,{...context,parentURL:pathToFileURL(resolvePath('vendor/anchor.mjs')).href});
  }
  try { return await nextResolve(specifier,context); }
  catch(error) {
    if(specifier.startsWith('.') && !/\.[a-z]+$/i.test(specifier)) return nextResolve(specifier+'.js',context);
    throw error;
  }
}
export { resolveHook as resolve };
