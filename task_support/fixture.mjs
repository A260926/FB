import ASS from '../src/index.js';
export async function mount({width=640,height=360,content,options={}}={}) {
  content ??= await fetch('/inputs/mixed.ass').then(r=>r.text());
  const host=document.createElement('div');host.style.cssText=`position:relative;width:${width}px;height:${height}px;background:#142238;margin:20px;`;
  const video=document.createElement('video');video.style.cssText='display:block;width:100%;height:100%';
  host.append(video);document.body.append(host);
  const ass=new ASS(content,video,{container:host,...options});
  await document.fonts.ready;await new Promise(requestAnimationFrame);
  return {ass,video,host,seek(time){ass.delay=-time;},async resize(w,h){host.style.width=w+'px';host.style.height=h+'px';await new Promise(requestAnimationFrame);await new Promise(requestAnimationFrame);},dispose(){ass.destroy();host.remove();}};
}
