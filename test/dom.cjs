'use strict';
// Deterministic DOM/canvas surface for exercising editor production methods.
function installDOM() {
  const draws = [];
  const context = {fillRect(...a){draws.push({kind:'rect',args:a,color:this.fillStyle});},fillText(...a){draws.push({kind:'text',args:a});},scale(){}};
  const element = tag => ({tagName:tag.toUpperCase(),style:{},children:[],events:{},offsetWidth:80,offsetHeight:16,offsetTop:10,value:'',
    appendChild(x){this.children.push(x);return x;},removeChild(x){this.children.splice(this.children.indexOf(x),1);},
    addEventListener(n,fn){(this.events[n]??=[]).push(fn);},dispatch(n,e={}){for(const f of this.events[n]||[])f({target:this,...e});},
    getContext(){return context;},select(){this.selectionStart=0;this.selectionEnd=this.value.length;},focus(){},blur(){}});
  global.window={devicePixelRatio:1,addEventListener(){}};
  global.document={createElement:element,body:element('body'),addEventListener(){}};
  return {draws,context};
}
module.exports={installDOM};
