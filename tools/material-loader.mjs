// MWC emits extensionless stylesheet-module imports for browser bundlers.
// Resolve only those package-relative imports; production sources stay intact.
export async function resolve(specifier, context, nextResolve) {
  try { return await nextResolve(specifier, context); }
  catch (error) {
    if (error.code === 'ERR_MODULE_NOT_FOUND' && context.parentURL?.includes('/node_modules/@material/') && specifier.startsWith('.') && !specifier.endsWith('.js')) {
      return nextResolve(specifier + '.js', context);
    }
    throw error;
  }
}
