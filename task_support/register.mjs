import {registerHooks} from 'node:module';
import fs from 'node:fs';
const map={'three':new URL('../src/Three.js',import.meta.url).href,'three/webgpu':new URL('../src/Three.WebGPU.js',import.meta.url).href,'three/tsl':new URL('../src/Three.TSL.js',import.meta.url).href};
const interpreter=new URL('../vendor/wgsl_reflect/wgsl_reflect.module.js',import.meta.url).href;
registerHooks({
 resolve(specifier,context,nextResolve){return map[specifier]?{url:map[specifier],shortCircuit:true}:nextResolve(specifier,context);},
 load(url,context,nextLoad){
  if(url===interpreter){
   let source=fs.readFileSync(new URL(url),'utf8');
   // Source equivalent in interpreter-private.patch. No kernel-specific behavior is supplied.
   const anchor="const f=t.clone();f.createVariable('@local_invocation_id'";
   if(source.split(anchor).length!==2)throw Error('INTERPRETER_PATCH_SOURCE_MISMATCH');
   source=source.replace(anchor,"const f=t.clone();t.variables.forEach((r,n)=>{if(r.node instanceof H&&r.node.storage==='private')f.createVariable(n,r.value.clone())});f.createVariable('@local_invocation_id'");
   const initial='const _=p[0]*f[0],g=p[1]*f[1],x=[],y=[];for(';
   const perGroup='const r=new un;gn(a,o,u,s,r),xn(o,r);';
   if(source.split(initial).length!==2||source.split(perGroup).length!==2)throw Error('WORKGROUP_RESET_PATCH_SOURCE_MISMATCH');
   source=source.replace(initial,"const _=p[0]*f[0],g=p[1]*f[1],x=[],y=[];const __wgInitial=new Map();o.variables.forEach((r,n)=>{if(r.node instanceof H&&r.node.storage==='workgroup')__wgInitial.set(n,r.value.clone())});for(")
    .replace(perGroup,"__wgInitial.forEach((v,n)=>{o.variables.get(n).value=v.clone()});const r=new un;gn(a,o,u,s,r),xn(o,r);");
   return{format:'module',source,shortCircuit:true};
  }
  return nextLoad(url,context);
 }
});
