import {Window} from 'happy-dom';
export function createListDOM() {
  const window = new Window({url:'http://localhost/'});
  for (const name of ['window','document','navigator','HTMLElement','Element','Node','MutationObserver','getComputedStyle'])
    Object.defineProperty(globalThis,name,{value:name==='getComputedStyle'?window.getComputedStyle.bind(window):window[name],configurable:true});
  const viewport=document.createElement('div'), list=document.createElement('div');
  document.body.append(viewport); viewport.append(list);
  viewport.dataset.viewport=''; list.dataset.list='';
  const number=v=>parseFloat(v)||0;
  const height=el=>el===viewport?240:el===list?
    number(el.style.paddingTop)+number(el.style.paddingBottom)+Array.from(el.children).reduce((s,c)=>s+height(c),0):
    number(el.dataset.height)||number(el.style.height);
  Object.defineProperties(window.HTMLElement.prototype,{
    offsetHeight:{get(){return height(this)},configurable:true},
    offsetWidth:{get(){return 320},configurable:true},
    clientHeight:{get(){return height(this)},configurable:true},
    clientWidth:{get(){return 320},configurable:true},
    clientTop:{get(){return 0},configurable:true}
  });
  window.HTMLElement.prototype.getBoundingClientRect=function(){
    let top=0;
    if(this===list) top=-viewport.scrollTop;
    else if(this.parentNode===list){top=number(list.style.paddingTop)-viewport.scrollTop; for(let p=this.previousElementSibling;p;p=p.previousElementSibling)top+=height(p);}
    const h=height(this);return {x:0,y:top,top,bottom:top+h,left:0,right:320,width:320,height:h,toJSON(){return this}};
  };
  return {window,viewport,list,height,close:()=>window.happyDOM.abort()};
}
