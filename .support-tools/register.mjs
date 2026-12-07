import { registerHooks } from 'node:module';
import { readFileSync, existsSync } from 'node:fs';
registerHooks({
  resolve(specifier, context, next) {
    if (specifier.startsWith('.') && context.parentURL?.includes('/src/')) {
      const candidate = new URL(specifier + '.js', context.parentURL);
      if (existsSync(candidate)) return next(candidate.href, context);
    }
    return next(specifier, context);
  },
  load(url, context, next) {
    if (url.includes('/src/') && url.endsWith('.js')) return { format: 'module', source: readFileSync(new URL(url), 'utf8'), shortCircuit: true };
    return next(url, context);
  }
});
