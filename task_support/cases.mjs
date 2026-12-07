export async function runCases(cases, context, groups) {
 if(!Array.isArray(cases)||!cases.length)throw Error('no cases');
 for(const group of groups)if(!cases.some(c=>c.group===group))throw Error('missing group '+group);
 let count=0,results=[];
 for(const c of cases){
  if(c.skip||c.todo||typeof c.run!=='function')throw Error('skip/invalid case');
  let before=count;
  const check=(ok,message='check failed')=>{count++;if(!ok)throw Error(message)};
  await c.run({...context,check});
  if(count===before)throw Error('no assertions: '+c.name);
  results.push(c.name);
 }
 return {count,results};
}
