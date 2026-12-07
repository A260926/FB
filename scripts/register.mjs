import { registerHooks } from 'node:module';
// Node strips erasable TS natively. Resolve upstream .js specifiers to source .ts.
registerHooks({resolve(specifier,context,nextResolve){
 try{return nextResolve(specifier,context)}catch(error){
  if(error.code==='ERR_MODULE_NOT_FOUND' && /^(\.\/|\.\.\/)/.test(specifier) && specifier.endsWith('.js')){
   return nextResolve(specifier.slice(0,-3)+'.ts',context);
  }
  throw error;
 }
}});
