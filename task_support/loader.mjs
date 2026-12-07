import { registerHooks } from 'node:module';
import { extname } from 'node:path';
registerHooks({
  resolve(specifier, context, next) {
    if (specifier.startsWith('.') && !extname(specifier)) specifier += '.js';
    return next(specifier, context);
  },
  load(url, context, next) {
    return next(url, url.includes('/src/') ? { ...context, format: 'module' } : context);
  }
});
