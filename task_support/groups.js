export async function runGroups(tests, context) {
  const counts={};
  for(const name of ['ordering','ownership','hot']){
    if(typeof tests[name]!=='function')throw Error('missing group '+name);
    let checks=0;
    const check=(ok,message)=>{checks++;if(!ok)throw Error(message||name+' assertion failed');};
    await tests[name]({...context,check,skip(){throw Error('skipping group is unsupported');}});
    if(checks===0)throw Error('zero assertions '+name);
    counts[name]=checks;
  }
  return counts;
}
