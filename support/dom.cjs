'use strict';
// Small deterministic DOM host for the existing public manual-start API.
// It does not emulate iframe routing, layout, browser input, or the new feature.
class Node {
 constructor(doc,id,tag='DIV'){this.ownerDocument=doc;this.id=id;this.tagName=tag;this.nodeType=1;this.parentNode=null;this.children=[];this.className='';this.style={};this.contentEditable='inherit';this.listeners=new Map();}
 get nextSibling(){if(!this.parentNode)return null;const a=this.parentNode.children;return a[a.indexOf(this)+1]||null;}
 get nextElementSibling(){return this.nextSibling;}
 get firstChild(){return this.children[0]||null;}
 appendChild(n){return this.insertBefore(n,null);}
 insertBefore(n,ref){if(ref!==null&&!this.children.includes(ref))throw Error('Invalid reference');if(n===ref)return n;if(n.parentNode)n.parentNode.removeChild(n);const i=ref===null?this.children.length:this.children.indexOf(ref);this.children.splice(i,0,n);n.parentNode=this;const adopt=x=>{x.ownerDocument=this.ownerDocument;x.children.forEach(adopt);};adopt(n);return n;}
 removeChild(n){const i=this.children.indexOf(n);if(i<0)throw Error('Not a child');this.children.splice(i,1);n.parentNode=null;return n;}
 cloneNode(deep){const n=new Node(this.ownerDocument,this.id,this.tagName);n.className=this.className;if(deep)this.children.forEach(c=>n.appendChild(c.cloneNode(true)));return n;}
 addEventListener(t,f){if(!this.listeners.has(t))this.listeners.set(t,new Set());this.listeners.get(t).add(f);}
 removeEventListener(t,f){this.listeners.get(t)?.delete(f);}
 getBoundingClientRect(){return {left:0,top:0,width:100,height:50,right:100,bottom:50};}
 listenerCount(){return [...this.listeners.values()].reduce((a,s)=>a+s.size,0);}
}
function makeDocument(){const doc={};doc.documentElement=new Node(doc,'html','HTML');doc.body=new Node(doc,'body','BODY');doc.documentElement.appendChild(doc.body);doc.documentElement.parentNode=doc;doc.elementFromPoint=()=>doc.body;return doc;}
module.exports={Node,makeDocument};
