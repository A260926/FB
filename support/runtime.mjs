import ts from '../vendor/typescript/typescript.cjs';
import { registerHooks } from 'node:module';
import { readFileSync, existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
Object.assign(globalThis, { __VERSION__: "3.5.46", __CJS__: false, __FEATURE_PROD_HYDRATION_MISMATCH_DETAILS__: false, __DEV__: true, __TEST__: true, __BROWSER__: false, __GLOBAL__: false, __ESM_BUNDLER__: false, __ESM_BROWSER__: false, __SSR__: false, __COMPAT__: false, __FEATURE_SUSPENSE__: true, __FEATURE_OPTIONS_API__: true, __FEATURE_PROD_DEVTOOLS__: false });
const aliases = {
  '@vue/runtime-core': new URL('../packages/runtime-core/src/index.ts', import.meta.url).href,
  '@vue/runtime-test': new URL('../packages/runtime-test/src/index.ts', import.meta.url).href,
  '@vue/shared': new URL('../packages/shared/src/index.ts', import.meta.url).href,
  '@vue/reactivity': new URL('../packages/reactivity/src/index.ts', import.meta.url).href,
};
registerHooks({
  resolve(specifier, context, next) {
    if (aliases[specifier]) return { url: aliases[specifier], shortCircuit: true };
    if (specifier.startsWith('.') && context.parentURL) {
      const u = new URL(specifier, context.parentURL);
      if (!/\.[a-z]+$/i.test(u.pathname) && existsSync(fileURLToPath(u) + '.ts')) return { url: u.href + '.ts', shortCircuit: true };
      const index = new URL(u.href.replace(/\/?$/, '/') + 'index.ts');
      if (existsSync(fileURLToPath(index))) return { url: index.href, shortCircuit: true };
    }
    return next(specifier, context);
  },
  load(url, context, next) {
    if (url.endsWith('.ts')) return { format: 'module', source: ts.transpileModule(readFileSync(new URL(url), 'utf8'), { compilerOptions: { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.ESNext, verbatimModuleSyntax: true, useDefineForClassFields: false }, fileName: fileURLToPath(url) }).outputText, shortCircuit: true };
    return next(url, context);
  },
});
