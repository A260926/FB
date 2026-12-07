// Deterministic DOM subset for renderer/state ordering, not browser layout.
export function createDocument() {
  const doc={nodeType:9,activeElement:null};
  class Node {
    constructor(type,name='',data='') {Object.assign(this,{nodeType:type,localName:name,nodeName:name.toUpperCase(),data,ownerDocument:doc,parentNode:null,childNodes:[],namespaceURI:'http://www.w3.org/1999/xhtml',style:{cssText:'',setProperty(k,v){this[k]=v}},_attrs:new Map(),_events:new Map()});}
    get firstChild(){return this.childNodes[0]||null;}
    get lastChild(){return this.childNodes.at(-1)||null;}
    get nextSibling(){return this.parentNode?.childNodes[this.parentNode.childNodes.indexOf(this)+1]||null;}
    get previousSibling(){return this.parentNode?.childNodes[this.parentNode.childNodes.indexOf(this)-1]||null;}
    get attributes(){return [...this._attrs].map(([name,value])=>({name,value}));}
    get textContent(){return this.nodeType===3?this.data:this.childNodes.map(x=>x.textContent).join('');}
    set textContent(v){if(this.nodeType===3){this.data=String(v);return;}for(const c of [...this.childNodes])this.removeChild(c);if(v!=='')this.appendChild(doc.createTextNode(String(v)));}
    insertBefore(n,ref){if(ref===n)return n;if(ref!==null&&!this.childNodes.includes(ref))throw Error('Invalid reference');if(n.parentNode)n.parentNode.removeChild(n);const i=ref===null?this.childNodes.length:this.childNodes.indexOf(ref);this.childNodes.splice(i,0,n);n.parentNode=this;return n;}
    appendChild(n){return this.insertBefore(n,null);}
    removeChild(n){const i=this.childNodes.indexOf(n);if(i<0)throw Error('Not a child');this.childNodes.splice(i,1);n.parentNode=null;return n;}
    remove(){this.parentNode?.removeChild(this);}
    setAttribute(k,v){this._attrs.set(k,String(v));}
    getAttribute(k){return this._attrs.get(k)??null;}
    hasAttribute(k){return this._attrs.has(k);}
    removeAttribute(k){this._attrs.delete(k);}
    setAttributeNS(ns,k,v){this.setAttribute(k,v);}
    removeAttributeNS(ns,k){this.removeAttribute(k);}
    contains(n){for(;n;n=n.parentNode)if(n===this)return true;return false;}
    addEventListener(type,fn,capture=false){const k=type+':'+!!capture;const a=this._events.get(k)||[];a.push(fn);this._events.set(k,a);}
    removeEventListener(type,fn,capture=false){const k=type+':'+!!capture;this._events.set(k,(this._events.get(k)||[]).filter(x=>x!==fn));}
    focus(){doc.activeElement=this;}
    blur(){if(doc.activeElement===this)doc.activeElement=null;}
  }
  doc.createElement=name=>new Node(1,name);
  doc.createElementNS=(ns,name)=>{const n=doc.createElement(name);n.namespaceURI=ns;return n;};
  doc.createTextNode=text=>new Node(3,'',String(text));
  doc.documentElement=doc.createElement('html');doc.body=doc.createElement('body');doc.documentElement.appendChild(doc.body);
  return doc;
}
