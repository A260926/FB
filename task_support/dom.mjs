// Deterministic tree fixture for the RE:DOM public API. Not a browser implementation.
export class Node {
 static DOCUMENT_NODE=9;
 constructor(type=1,name='div',doc=null){this.nodeType=type;this.nodeName=name.toUpperCase();this.ownerDocument=doc;this.parentNode=null;this.childNodes=[];this.attributes={};this.style={setProperty(k,v){this[k]=v}};this.listeners={};}
 get firstChild(){return this.childNodes[0]||null}
 get nextSibling(){if(!this.parentNode)return null;const a=this.parentNode.childNodes;return a[a.indexOf(this)+1]||null}
 get previousSibling(){if(!this.parentNode)return null;const a=this.parentNode.childNodes;return a[a.indexOf(this)-1]||null}
 get isConnected(){let n=this;while(n.parentNode)n=n.parentNode;return n.nodeType===9}
 insertBefore(n,b){if(n===b)return n;if(b!==null&&b!==undefined&&b.parentNode!==this)throw Error('bad anchor');for(let p=this;p;p=p.parentNode)if(p===n)throw Error('cycle');if(n.parentNode)n.parentNode.removeChild(n);let i=b==null?this.childNodes.length:this.childNodes.indexOf(b);this.childNodes.splice(i,0,n);n.parentNode=this;return n}
 appendChild(n){return this.insertBefore(n,null)}
 removeChild(n){const i=this.childNodes.indexOf(n);if(i<0)throw Error('not a child');this.childNodes.splice(i,1);n.parentNode=null;return n}
 replaceChild(n,b){this.insertBefore(n,b);this.removeChild(b);return b}
 contains(n){for(;n;n=n.parentNode)if(n===this)return true;return false}
 setAttribute(k,v){this.attributes[k]=String(v)} removeAttribute(k){delete this.attributes[k]}
 setAttributeNS(ns,k,v){this.setAttribute(k,v)} removeAttributeNS(ns,k){this.removeAttribute(k)}
 addEventListener(k,v){this.listeners[k]=v} removeEventListener(k){delete this.listeners[k]}
 dispatchEvent(e){e.target=this;this.listeners[e.type]?.call(this,e);return true}
 get textContent(){return this.nodeType===3?this.nodeValue:this.childNodes.map(x=>x.textContent).join('')}
 set textContent(v){if(this.nodeType===3){this.nodeValue=String(v);return}for(const n of this.childNodes)n.parentNode=null;this.childNodes=[];if(v)this.appendChild(this.ownerDocument.createTextNode(v))}
}
export class Document extends Node {
 constructor(){super(9,'#document');this.ownerDocument=this;this.body=this.createElement('body');this.appendChild(this.body)}
 createElement(tag){return new Node(1,tag,this)}
 createElementNS(ns,tag){const n=this.createElement(tag);n.namespaceURI=ns;return n}
 createTextNode(v){const n=new Node(3,'#text',this);n.nodeValue=String(v);return n}
}
export function installDOM(){const document=new Document();Object.assign(globalThis,{Node,document,window:{}});return document}
