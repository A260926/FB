import {Window} from 'happy-dom';
export function setupDOM(){
 const window=new Window({url:'http://localhost/'});
 for(const name of ['window','document','navigator','HTMLElement','Element','Node','Text','MutationObserver','DOMParser','Range','getComputedStyle','innerHeight','innerWidth'])
  Object.defineProperty(globalThis,name,{value:name==='getComputedStyle'?window.getComputedStyle.bind(window):window[name],configurable:true});
 // Stable non-layout geometry: tests must explicitly assert DOM/model positions.
 return {window,close:()=>window.happyDOM.abort()};
}
