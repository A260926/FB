// MIT. Keep extensionless upstream modules intact on disk.
export async function resolve(specifier, context, next) {
 if (specifier.startsWith('.') && context.parentURL?.includes('/src/') && !/\.[a-z]+$/i.test(specifier)) specifier += '.js';
 return next(specifier, context);
}
export async function load(url, context, next) {
 if (url.includes('/src/') && !url.includes('/vendor/') && url.endsWith('.js')) {
  return {format:'module',source:await (await import('node:fs/promises')).readFile(new URL(url),'utf8'),shortCircuit:true};
 }
 return next(url,context);
}
