// Lets Node load src/ and @videojs/vhs-utils/es directly: both use
// extensionless import specifiers that only the bundler resolves.
import { registerHooks } from 'node:module';

registerHooks({
  resolve(specifier, context, nextResolve) {
    try {
      return nextResolve(specifier, context);
    } catch (err) {
      if (err && err.code === 'ERR_MODULE_NOT_FOUND' && !(/\.[cm]?js$/).test(specifier)) {
        return nextResolve(specifier + '.js', context);
      }
      throw err;
    }
  }
});
