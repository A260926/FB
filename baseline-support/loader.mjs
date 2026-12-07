import { registerHooks } from 'node:module';
import { existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

// Resolve upstream extensionless ES modules without Babel or npm install.
registerHooks({
  resolve(specifier, context, nextResolve) {
    if (specifier === 'mocha') {
      return { url: 'data:text/javascript,export {describe,it} from "node:test";', shortCircuit: true };
    }
    if (specifier.startsWith('.') && context.parentURL?.startsWith('file:')) {
      const url = new URL(specifier, context.parentURL);
      if (!existsSync(fileURLToPath(url)) && existsSync(fileURLToPath(url) + '.js')) {
        url.pathname += '.js';
        return { url: url.href, shortCircuit: true };
      }
    }
    return nextResolve(specifier, context);
  },
  load(url, context, nextLoad) {
    return nextLoad(url, url.startsWith('file:') && url.endsWith('.js')
      ? { ...context, format: 'module' } : context);
  },
});
