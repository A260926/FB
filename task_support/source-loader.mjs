import { existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
export async function resolve(specifier, context, next) {
  if (specifier === 'preact') return {url:new URL('../src/index.js',import.meta.url).href,shortCircuit:true};
  if (specifier.startsWith('.') && context.parentURL) {
    const u=new URL(specifier,context.parentURL);
    if (!/\.[a-z]+$/i.test(u.pathname)) {
      for(const suffix of ['.js','/index.js']) if(existsSync(fileURLToPath(u)+suffix)) return {url:u.href+suffix,shortCircuit:true};
    }
  }
  return next(specifier,context);
}
