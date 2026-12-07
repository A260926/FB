import {JSDOM} from 'jsdom';
export function installDOM(){
 const dom=new JSDOM('<!doctype html><html><head></head><body><div id="calendar"></div></body></html>',{pretendToBeVisual:true,url:'http://localhost/'});
 for(const k of ['window','document','navigator','HTMLElement','Element','Node','CustomEvent','MouseEvent','Event','DOMParser','getComputedStyle']) Object.defineProperty(globalThis,k,{value:dom.window[k],configurable:true,writable:true});
 globalThis.requestAnimationFrame=dom.window.requestAnimationFrame.bind(dom.window);
 globalThis.cancelAnimationFrame=dom.window.cancelAnimationFrame.bind(dom.window);
 globalThis.ResizeObserver=class {observe(){} disconnect(){} unobserve(){}};
 return dom;
}
