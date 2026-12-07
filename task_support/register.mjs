import {registerHooks,stripTypeScriptTypes} from 'node:module';
import {readFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
// Node 26 erases types but does not lower TS parameter properties.
// Lower the one upstream parameter property to its exact JS assignment.
// The source file remains byte-for-byte upstream; no compiler dependency is used.
registerHooks({
 load(url,context,next) {
  if(url.endsWith('.ts')) {
   let source=readFileSync(fileURLToPath(url),'utf8');
   if(url.endsWith('/src/storage.ts')) source=source.replace(
    'constructor(private cache: Record<string, T>) {}',
    'private cache: Record<string, T>; constructor(cache: Record<string, T>) { this.cache = cache; }'
   );
   return {format:'module',shortCircuit:true,source:stripTypeScriptTypes(source,{mode:'strip',sourceUrl:url})};
  }
  return next(url,context);
 }
});
