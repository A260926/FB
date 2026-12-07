import {registerHooks} from 'node:module';
import {extname} from 'node:path';
// Preserve upstream extensionless ESM imports. No production source transformation.
registerHooks({resolve(specifier, context, nextResolve) {
  try {return nextResolve(specifier, context);}
  catch (error) {
    if (error.code === 'ERR_MODULE_NOT_FOUND' && specifier.startsWith('.') && !extname(specifier)) {
      return nextResolve(specifier + '.js', context);
    }
    throw error;
  }
}});
