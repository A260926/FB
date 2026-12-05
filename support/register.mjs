import { registerHooks } from 'node:module';
import { existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
registerHooks({ resolve(specifier, context, next) {
  if (specifier.startsWith('.') && context.parentURL) {
    const url=new URL(specifier,context.parentURL);
    if (!/\.[cm]?js$/.test(url.pathname) && existsSync(fileURLToPath(url)+'.js')) return next(url.href+'.js',context);
  }
  return next(specifier,context);
} });
