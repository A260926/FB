import {registerHooks} from 'node:module';
import {existsSync} from 'node:fs';
const root = new URL('../src/',import.meta.url);
registerHooks({
  resolve(s, ctx, next) {
    if (s.startsWith('.') && ctx.parentURL && !s.endsWith('.js')) {
      const dest=new URL(s+'.js',ctx.parentURL);
      if (dest.href.startsWith(root.href) && existsSync(dest)) return next(dest.href,ctx);
    }
    return next(s,ctx);
  }
});
