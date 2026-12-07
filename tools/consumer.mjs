import {scenario,mouse,frame} from './harness.mjs';
import {createBoundaryManager} from '../app/boundaries.mjs';
import {mountWorkbench} from '../app/workbench.mjs';
const center=e=>{const r=e.getBoundingClientRect();return [r.x+r.width/2,r.y+r.height/2];};
const click=async(x,y)=>{await mouse('mousePressed',x,y);await mouse('mouseReleased',x,y);await frame();};
export async function consume(){
  await scenario('production-consumer',async({equal,check})=>{
    const root=document.createElement('main'),host=document.createElement('div');document.body.append(root,host);
    const app=mountWorkbench(root,host);const p=app.open(null),q=app.open(p.id);
    const child=host.querySelector('[data-layer="'+q.id+'"]');check(child && !root.contains(child),'actual portal rendering');
    await click(...center(child.querySelector('strong')));equal(app.store.snapshot().length,2,'portal child is logically inside parent');
    await click(950,700);equal(app.store.snapshot().map(x=>x.id),[p.id],'one outside gesture dismisses only child');
    await click(950,700);equal(app.store.snapshot().length,0,'next gesture dismisses parent');
    app.destroy();await click(950,700);root.remove();host.remove();
  });
  await scenario('capture-hit',async({equal,check})=>{
    const layer=document.createElement('div'),captor=document.createElement('button');layer.className='layer';layer.style.cssText='left:20px;top:50px;width:150px;height:120px';captor.textContent='outside capture';captor.style.cssText='position:absolute;left:400px;top:300px;width:160px;height:50px';document.body.append(layer,captor);
    let dismissed=0,upTarget=null;const manager=createBoundaryManager({document});manager.register({id:'x',roots:[layer],onDismiss(){dismissed++;}});
    captor.addEventListener('pointerdown',e=>captor.setPointerCapture(e.pointerId));captor.addEventListener('pointerup',e=>upTarget=e.target);
    await mouse('mousePressed',450,320);await mouse('mouseMoved',70,90);await mouse('mouseReleased',70,90);await frame();
    check(upTarget===captor,'real pointer capture retargeted pointerup');equal(dismissed,0,'end hit inside layer despite captured target');
    await click(950,700);equal(dismissed,1,'real outside pair dismisses');manager.dispose();layer.remove();captor.remove();
  });
}
