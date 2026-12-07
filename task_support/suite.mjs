export async function run(mode) {
 const groups=mode==='baseline'?['measure_tree','softcap_resize','stability_cleanup']:['content_tree','gesture_limits','ownership_lifecycle'];
 const module=await import(mode==='baseline'?'/task_support/baseline.mjs':'/test/content-observation.mjs');
 const results=[];
 for(const group of groups) {
  if(typeof module[group]!=='function')throw Error(`Missing exported test function ${group}`);
  let assertions=0;
  const c={check(condition,label){if(!condition)throw Error(`${group}: ${label}`);assertions++;},mouse:globalThis.taskMouse};
  await module[group](c);
  if(assertions<4)throw Error(`${group}: expected at least four content assertions, got ${assertions}`);
  results.push({group,assertions});
 }
 return results;
}
