export function fixture(){
 const el=document.createElement('div');el.style.cssText='position:fixed;left:0;top:0;width:120px;height:120px;background:#abcdef;touch-action:none';
 const box=document.createElement('div');box.style.cssText='width:20px;height:20px;background:black';el.append(box);document.body.append(el);
 const manager=new Hammer.Manager(el,{inputClass:Hammer.PointerEventInput,recognizers:[]});
 const send=(type,id,x,y,target=el)=>target.dispatchEvent(new PointerEvent(type,{pointerId:id,pointerType:'touch',clientX:x,clientY:y,button:0,buttons:type==='pointerup'?0:1,bubbles:true,cancelable:true}));
 return {el,box,manager,send,cleanup(){manager.destroy();el.remove();}};
}
