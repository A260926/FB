import fs from 'node:fs';
import { pathToFileURL } from 'node:url';
export const groups=['geometry','coordinates','fit','handoff'];
export function requireCaseFile(file) {
  if(!fs.existsSync(file)||!fs.statSync(file).isFile()||!fs.readFileSync(file,'utf8').trim())throw Error('Missing or empty tests/affine.mjs');
}
export async function runGroups(file,page) {
  requireCaseFile(file);
  const mod=await import(pathToFileURL(file).href+'?run='+Date.now());
  if(!mod.cases||Object.keys(mod.cases).sort().join(',')!==[...groups].sort().join(','))throw Error('Export exactly the four required cases');
  const observations=[];
  for(const group of groups){
    if(typeof mod.cases[group]!=='function')throw Error('Missing function '+group);
    let count=0,active=true,failure;
    const check=(condition,label)=>{if(!active)throw Error('Late check '+group);if(typeof condition!=='boolean'||!condition){failure=Error(group+': '+label);throw failure;}count++;};
    try{const result=await mod.cases[group]({check,page});if(result!==undefined)throw Error('Cases cannot skip or return a result: '+group);}finally{active=false;}
    if(failure)throw failure;
    if(count<2)throw Error('At least two executed checks required: '+group);
    observations.push({group,checks:count});
  }
  return observations;
}
