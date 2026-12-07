export async function invoke(url,minimum){
  let checks=0;const m=await import(url+'?run='+crypto.randomUUID());
  if(typeof m.run!=='function')throw Error(url+': missing run');
  await m.run({check(value,message){if(value!==true)throw Error(message||'assertion');checks++;}});
  if(checks<minimum)throw Error(url+': too few assertions '+checks);
  return {checks};
}
