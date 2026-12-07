function waitFor(predicate, label) {
  return new Promise((resolve,reject) => {
    const deadline = performance.now() + 2500;
    const tick = () => { if (predicate()) resolve(); else if (performance.now() > deadline) reject(Error('timeout: '+label)); else setTimeout(tick,5); };
    tick();
  });
}
function box(parent, css) {
  const el=document.createElement('div'); el.style.cssText=css; parent.append(el); return el;
}
async function observe(target,options) {
  const records=[]; let bound;
  const io=new IntersectionObserver(function(entries,observer){ bound=this===observer; records.push(...entries); }, options);
  io.observe(target);
  await waitFor(()=>records.length>0,'initial observation');
  return {io,records,get bound(){return bound;}};
}
const latest = watch => watch.records[watch.records.length-1];
export default async ({assert,equal,near}) => {
  const ctor=new IntersectionObserver(()=>{}, {rootMargin:'10px 5%',threshold:[1,0,0.5,0.5]});
  equal(ctor.rootMargin,'10px 5% 10px 5%'); equal(ctor.thresholds,[0,0.5,1]); ctor.disconnect();
  let invalid=false; try {new IntersectionObserver(()=>{}, {threshold:2});} catch {invalid=true;} assert(invalid,'invalid threshold rejected');
  const root=box(document.body,'position:absolute;left:20px;top:20px;width:200px;height:100px;overflow:hidden');
  const parent=box(root,'position:absolute;left:10px;top:10px;width:100px;height:80px;overflow:hidden');
  const target=box(parent,'position:absolute;left:80px;top:10px;width:40px;height:40px');
  const watch=await observe(target,{root,threshold:[0,0.5,1]});
  assert(watch.bound,'callback this equals observer');
  near(latest(watch).intersectionRatio,0.5); near(latest(watch).intersectionRect.width,20);
  near(latest(watch).rootBounds.width,200); assert(latest(watch).isIntersecting);
  const ratios=[latest(watch).intersectionRatio];
  target.style.left='40px'; document.dispatchEvent(new Event('scroll'));
  await waitFor(()=>latest(watch).intersectionRatio===1,'full visible'); ratios.push(latest(watch).intersectionRatio);
  target.style.left='100px'; document.dispatchEvent(new Event('scroll'));
  await waitFor(()=>latest(watch).intersectionRatio===0,'edge');
  assert(latest(watch).isIntersecting,'edge contact remains intersecting'); ratios.push(latest(watch).intersectionRatio);
  target.style.left='101px'; document.dispatchEvent(new Event('scroll'));
  await waitFor(()=>latest(watch).isIntersecting===false,'outside'); ratios.push(latest(watch).intersectionRatio);
  target.style.left='40px'; document.dispatchEvent(new Event('scroll'));
  await waitFor(()=>latest(watch).intersectionRatio===1,'visible before removal');
  target.remove(); await waitFor(()=>latest(watch).isIntersecting===false,'removed target');
  watch.io.unobserve(target); equal(watch.io._observationTargets.length,0);
  watch.io.disconnect(); root.remove();
  const marginRoot=box(document.body,'position:absolute;left:20px;top:20px;width:200px;height:100px;overflow:hidden');
  const marginTarget=box(marginRoot,'position:absolute;left:190px;top:10px;width:40px;height:40px');
  const margin=await observe(marginTarget,{root:marginRoot,rootMargin:'20px',threshold:[0,0.5,1]});
  near(latest(margin).intersectionRatio,0.75); near(latest(margin).rootBounds.width,240); near(latest(margin).rootBounds.height,140);
  margin.io.disconnect(); marginRoot.remove();
  const frame=document.createElement('iframe'); frame.style.cssText='position:absolute;left:10px;top:200px;width:180px;height:120px;border:0';
  const loaded=new Promise(resolve=>frame.onload=resolve);
  frame.srcdoc='<!doctype html><style>html,body{margin:0;overflow:hidden}#target{position:absolute;left:160px;top:10px;width:40px;height:40px}</style><div id="target"></div>';
  document.body.append(frame); await loaded;
  const frameTarget=frame.contentDocument.getElementById('target');
  const framed=await observe(frameTarget,{threshold:[0,0.5,1]});
  near(latest(framed).intersectionRatio,0.5); near(latest(framed).intersectionRect.width,20); assert(latest(framed).target===frameTarget,'original iframe target');
  framed.io.disconnect(); equal(framed.io._monitoringDocuments.length,0); frame.remove();
  return {constructor:true,nestedClipRatios:ratios,rootMarginRatio:0.75,sameOriginFrameRatio:0.5,removedTarget:true,disconnected:true,source:'unmodified intersection-observer.js',newScrollMarginImplemented:false};
};
