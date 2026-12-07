// Fixed application observations. No camera implementation is supplied here.
export async function baseline(page) {
  return page.evaluate(async()=>{
    const settle=()=>new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
    const checks=[];
    function check(ok,label){if(!ok)throw Error(label);checks.push(label);}
    for(const kind of ['dom','svg']){
      const v=remount(kind,false);await settle();
      const before=v.screenPoint('anchor');
      v.camera.moveTo(35,22);await settle();
      const moved=v.screenPoint('anchor');
      check(Math.abs(moved.x-before.x-35)<.05&&Math.abs(moved.y-before.y-22)<.05,kind+' real controller translation 35/22');
      v.zoomClient(moved.x,moved.y,1.5);await settle();
      const zoomed=v.screenPoint('anchor');
      check(Math.abs(zoomed.x-moved.x)<.05&&Math.abs(zoomed.y-moved.y)<.05,kind+' existing anchored zoom');
      check(Math.abs(v.camera.getTransform().scale-1.5)<1e-9,kind+' scale=1.5');
    }
    const probe=remount('svg',true);await settle();
    const gap={rotateTo:typeof probe.camera.rotateTo,viewBoxAfterInit:probe.owner.getAttribute('viewBox'),originalViewBox:probe.initial.viewBox};
    return {checks:checks.length,labels:checks,gap};
  });
}
export async function target(page) {
  const observations=[];
  const check=(ok,label)=>{if(!ok)throw Error(label);observations.push(label);};
  for(const kind of ['dom','svg']){
    const rotation=await page.evaluate(async kind=>{
      const v=remount(kind,true);await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
      const before=v.screenPoint('anchor');const initialModel={...v.camera.getTransform()},initialScale=initialModel.scale;
      v.rotateClient(before.x,before.y,.73);
      await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
      const after=v.screenPoint('anchor'),model={...v.camera.getTransform()};
      return {before,after,model,initialModel,initialScale,viewBox:v.owner.getAttribute('viewBox'),initial:v.initial,parentTransform:v.parent.getAttribute('transform'),ownerTransform:v.owner.style.transform};
    },kind);
    check(Math.hypot(rotation.after.x-rotation.before.x,rotation.after.y-rotation.before.y)<.2,kind+' rotated anchor remains at screen point');
    check(Math.abs(rotation.model.angle-.73)<1e-9&&Math.abs(rotation.model.scale-rotation.initialScale)<1e-9,kind+' own camera angle/scale');
    check(rotation.initialModel.x===0&&rotation.initialModel.y===0&&rotation.initialModel.scale===1&&rotation.initialModel.angle===0,kind+' initial model excludes parent transform');
    check(rotation.viewBox===rotation.initial.viewBox&&rotation.parentTransform===rotation.initial.parentTransform&&rotation.ownerTransform===rotation.initial.ownerTransform,kind+' external transforms preserved');
    const drag=await page.evaluate(kind=>{
      const v=views[kind];v.host.scrollIntoView({block:'center'});const r=v.owner.getBoundingClientRect();return {x:r.left+r.width*.4,y:r.top+r.height*.4,before:v.screenPoint('anchor')};
    },kind);
    await page.mouse('mousePressed',drag.x,drag.y,{button:'left',buttons:1,clickCount:1});
    await page.mouse('mouseMoved',drag.x+32,drag.y-17,{button:'left',buttons:1});
    await page.mouse('mouseReleased',drag.x+32,drag.y-17,{button:'left',buttons:0,clickCount:1});
    const dragged=await page.evaluate(async kind=>{await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));return views[kind].screenPoint('anchor');},kind);
    check(Math.hypot(dragged.x-drag.before.x-32,dragged.y-drag.before.y+17)<.3,kind+' native mouse displacement uses parent inverse');
    const wheel=await page.evaluate(kind=>{const v=views[kind],r=v.owner.getBoundingClientRect();return {x:r.left+r.width*.45,y:r.top+r.height*.45,scale:v.camera.getTransform().scale};},kind);
    // Browser coordinate -> current drawing point is sampled via the rendered matrix,
    // independently of production coordinate conversion.
    await page.evaluate(({kind,x,y})=>{
      const v=views[kind];if(kind==='svg'){window.sampleWorld=new DOMPoint(x,y).matrixTransform(v.target.getScreenCTM().inverse());}
      else{
        // Three zero-size markers supply the actual world -> client basis.
        const make=(a,b)=>{const p=document.createElement('i');Object.assign(p.style,{position:'absolute',left:a+'px',top:b+'px',width:'0',height:'0'});v.target.append(p);const r=p.getBoundingClientRect();p.remove();return {x:r.left,y:r.top};};
        const a=make(0,0),b=make(1,0),c=make(0,1);const actual=new DOMMatrix([b.x-a.x,b.y-a.y,c.x-a.x,c.y-a.y,a.x,a.y]);window.sampleWorld=new DOMPoint(x,y).matrixTransform(actual.inverse());
      }
    },{kind,...wheel});
    await page.mouse('mouseWheel',wheel.x,wheel.y,{deltaX:0,deltaY:-64});
    const zoom=await page.evaluate(async kind=>{
      const v=views[kind];await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
      const p=window.sampleWorld;let result;
      if(kind==='svg')result=new DOMPoint(p.x,p.y).matrixTransform(v.target.getScreenCTM());
      else{const n=document.createElement('i');Object.assign(n.style,{position:'absolute',left:p.x+'px',top:p.y+'px',width:'0',height:'0'});v.target.append(n);const r=n.getBoundingClientRect();result={x:r.left,y:r.top};n.remove();}
      return {x:result.x,y:result.y,scale:v.camera.getTransform().scale,angle:v.camera.getTransform().angle};
    },kind);
    check(zoom.scale>wheel.scale&&Math.hypot(zoom.x-wheel.x,zoom.y-wheel.y)<.3,kind+' native wheel keeps sampled drawing point');
    check(Math.abs(zoom.angle-.73)<1e-9,kind+' wheel retains rotation');
    const fitted=await page.evaluate(async kind=>{
      const v=views[kind],rect=drawing.fit;v.fit();await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
      // Compare four corners in viewport-local axes, including SVG letterboxing.
      let coords=[];
      for(const [x,y] of [[rect.left,rect.top],[rect.right,rect.top],[rect.right,rect.bottom],[rect.left,rect.bottom]]){
        if(kind==='svg'){
          const p=new DOMPoint(x,y).matrixTransform(v.target.getScreenCTM());
          const r=v.owner.getBoundingClientRect();coords.push({x:p.x-r.left,y:p.y-r.top});
        }else{
          const n=document.createElement('i');Object.assign(n.style,{position:'absolute',left:x+'px',top:y+'px',width:'0',height:'0'});v.target.append(n);
          // DOM local viewport uses native offset-free layout and owner transform basis.
          const screen=n.getBoundingClientRect();n.remove();
          const probe=document.createElement('i');Object.assign(probe.style,{position:'absolute',left:'0',top:'0',width:'0',height:'0'});v.owner.append(probe);const a=probe.getBoundingClientRect();probe.style.left='100px';const b=probe.getBoundingClientRect();probe.style.left='0';probe.style.top='100px';const c=probe.getBoundingClientRect();probe.remove();
          const matrix=new DOMMatrix([(b.left-a.left)/100,(b.top-a.top)/100,(c.left-a.left)/100,(c.top-a.top)/100,a.left,a.top]);const p=new DOMPoint(screen.left,screen.top).matrixTransform(matrix.inverse());coords.push({x:p.x,y:p.y});
        }
      }
      const xs=coords.map(p=>p.x),ys=coords.map(p=>p.y);return {left:Math.min(...xs),right:Math.max(...xs),top:Math.min(...ys),bottom:Math.max(...ys),width:440,height:300,angle:v.camera.getTransform().angle};
    },kind);
    check(fitted.left>=-.3&&fitted.top>=-.3&&fitted.right<=fitted.width+.3&&fitted.bottom<=fitted.height+.3,kind+' fitted corners remain in viewport');
    check(Math.abs(fitted.left+fitted.right-fitted.width)<.4&&Math.abs(fitted.top+fitted.bottom-fitted.height)<.4,kind+' fit centers projected rectangle');
    check(Math.min(Math.abs(fitted.right-fitted.left-fitted.width),Math.abs(fitted.bottom-fitted.top-fitted.height))<.5,kind+' fit is tight');
    const handoff=await page.evaluate(async kind=>{
      const v=views[kind],rect=v.owner.getBoundingClientRect();
      v.camera.smoothZoomAbs(rect.width*.5,rect.height*.5,2.1);v.camera.smoothMoveTo(120,90);
      await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
      const before=v.screenPoint('anchor');v.rotateClient(before.x,before.y,-.41);
      await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
      const after=v.screenPoint('anchor'),model={...v.camera.getTransform()};
      await new Promise(r=>setTimeout(r,750));
      const late=v.screenPoint('anchor'),end={...v.camera.getTransform()};
      return {before,after,late,model,end};
    },kind);
    check(Math.hypot(handoff.before.x-handoff.after.x,handoff.before.y-handoff.after.y)<.3,kind+' rotation takes current animation position');
    check(Math.hypot(handoff.after.x-handoff.late.x,handoff.after.y-handoff.late.y)<.3&&Math.abs(handoff.end.angle+.41)<1e-9&&Math.abs(handoff.end.scale-handoff.model.scale)<1e-9,kind+' old animations cannot overwrite new anchor');
    const rejected=await page.evaluate(kind=>{
      const v=views[kind],snapshot=JSON.stringify({...v.camera.getTransform()});let invalid=false,min=false,singular=false;
      try{v.camera.rotateTo(0,0,NaN);}catch(e){invalid=e instanceof TypeError;}
      const afterInvalid=JSON.stringify({...v.camera.getTransform()});v.camera.setMinZoom(5);
      try{v.fit();}catch(e){min=e instanceof RangeError;}
      const afterMin=JSON.stringify({...v.camera.getTransform()});v.camera.setMinZoom(.05);
      const original=kind==='dom'?v.owner.style.transform:v.parent.getAttribute('transform');
      if(kind==='dom')v.owner.style.transform='matrix(0,0,0,1,0,0)';else v.parent.setAttribute('transform','matrix(0 0 0 1 0 0)');
      try{v.camera.rotateTo(0,0,.6);}catch(e){singular=e instanceof RangeError;}
      const afterSingular=JSON.stringify({...v.camera.getTransform()});
      if(kind==='dom')v.owner.style.transform=original;else v.parent.setAttribute('transform',original);
      v.camera.setMaxZoom(.2);v.fit();const limited=v.camera.getTransform().scale;v.camera.setMaxZoom(8);
      return {invalid,min,singular,unchanged:[afterInvalid,afterMin,afterSingular].every(s=>s===snapshot),limited};
    },kind);
    check(rejected.invalid&&rejected.min&&rejected.singular&&rejected.unchanged,kind+' rejected operations preserve camera');
    check(Math.abs(rejected.limited-.2)<1e-9,kind+' fit respects maxZoom');
  }
  const sample=await page.evaluate(async()=>{
    for(const kind of ['dom','svg'])remount(kind,true);
    await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
    const r=document.getElementById('rotate').getBoundingClientRect();
    return {x:r.left+r.width/2,y:r.top+r.height/2,points:{dom:views.dom.screenPoint('anchor'),svg:views.svg.screenPoint('anchor')}};
  });
  await page.mouse('mousePressed',sample.x,sample.y,{button:'left',buttons:1,clickCount:1});
  await page.mouse('mouseReleased',sample.x,sample.y,{button:'left',buttons:0,clickCount:1});
  const example=await page.evaluate(async()=>{await new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));return Object.fromEntries(Object.entries(views).map(([kind,v])=>[kind,{angle:v.camera.getTransform().angle,point:v.screenPoint('anchor')}]));});
  for(const kind of ['dom','svg'])check(Math.abs(example[kind].angle-Math.PI/6)<1e-9&&Math.hypot(example[kind].point.x-sample.points[kind].x,example[kind].point.y-sample.points[kind].y)<.3,kind+' example rotation button calls production camera');
  return observations;
}
