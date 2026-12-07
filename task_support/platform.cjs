const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const ts = require('../vendor/typescript/typescript.js');
const domino = require('../vendor/domino');
const root = path.resolve(__dirname, '..');
const compiled = new Map();
function code(file) {
  if (!compiled.has(file)) compiled.set(file, ts.transpileModule(fs.readFileSync(file, 'utf8'), {
    compilerOptions: {module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2020, esModuleInterop: true}, fileName: file
  }).outputText);
  return compiled.get(file);
}
function createDesktop() {
  const storage = new Map(), realms = [], jobs = new Map(); let next = 1;
  function schedule(fn, repeat) { const id = next++; jobs.set(id, {fn, repeat}); return id; }
  function tick() { for (const [id,j] of [...jobs]) { if (!jobs.has(id)) continue; if (!j.repeat) jobs.delete(id); j.fn(); } }
  function realm(url = 'https://desktop.test/', opener = null) {
    const dom = domino.createWindow('<html><head></head><body></body></html>', url);
    const win = Object.create(dom); win.document = dom.document;
    for (const [key,value] of Object.entries({offsetWidth:1000,offsetHeight:700,clientWidth:1000,clientHeight:700,offsetLeft:0,offsetTop:0})) {
      if (!Object.getOwnPropertyDescriptor(dom.HTMLElement.prototype,key)) Object.defineProperty(dom.HTMLElement.prototype,key,{get(){return value;},configurable:true});
    }
    dom.HTMLElement.prototype.getBoundingClientRect = function(){return {left:0,top:0,right:1000,bottom:700,width:1000,height:700,x:0,y:0};};
    const listeners = new Map();
    win.addEventListener = (n,f) => {if(!listeners.has(n)) listeners.set(n,new Set()); listeners.get(n).add(f);};
    win.removeEventListener = (n,f) => listeners.get(n)?.delete(f);
    win.dispatchEvent = e => {for(const f of [...(listeners.get(e.type)||[])]) f(e); return true;};
    const globals = {window:win,self:win,console, URL, screenX:100, screenY:100, screenLeft:100, screenTop:100, closed:false, opener,
      localStorage:{setItem:(k,v)=>storage.set(k,v),getItem:k=>storage.get(k)??null,removeItem:k=>storage.delete(k)},
      setTimeout:f=>schedule(f,false),clearTimeout:id=>jobs.delete(id),setInterval:f=>schedule(f,true),clearInterval:id=>jobs.delete(id),
      ResizeObserver:class {observe(){} disconnect(){}}, requestAnimationFrame:f=>schedule(f,false), cancelAnimationFrame:id=>jobs.delete(id),
      moveTo(x,y){this.screenX=x;this.screenY=y;}, focus(){},
      close(){if(this.closed)return;this.dispatchEvent({type:'beforeunload'});this.closed=true;},
      open(childUrl){return realm(childUrl,win).window;},
      CustomEvent:class {constructor(type,init){this.type=type;Object.assign(this,init);}}
    };
    for (const [key,value] of Object.entries(globals)) Object.defineProperty(win,key,{value,writable:true,configurable:true});
    const context = vm.createContext(win), modules = new Map();
    function load(file) {
      file=path.resolve(file);if(modules.has(file))return modules.get(file).exports;
      const m={exports:{}};modules.set(file,m);
      const req = name => {if(!name.startsWith('.'))throw Error('Unexpected dependency '+name);let p=path.resolve(path.dirname(file),name);if(!path.extname(p))p+='.ts';return load(p);};
      new vm.Script('(function(require,module,exports){'+code(file)+'\n})',{filename:file}).runInContext(context)(req,m,m.exports);
      return m.exports;
    }
    const {VirtualLayout}=load(path.join(root,'src/ts/virtual-layout.ts'));
    const bound=[];
    const layout = new VirtualLayout(win.document.body,(container,config)=>{const component={state:config.componentState,serial:bound.length};bound.push(component);container.element.textContent=JSON.stringify(component.state);return {component,virtual:false};},()=>{});
    const createLayout=(container)=>new VirtualLayout(container,(c,config)=>{const component={state:config.componentState,serial:bound.length};bound.push(component);c.element.textContent=JSON.stringify(component.state);return {component,virtual:false};},()=>{});
    const key=(target,type,fields={})=>{const event=dom.document.createEvent('Event');event.initEvent(type,true,true);for(const [name,value]of Object.entries(fields))Object.defineProperty(event,name,{value});target.dispatchEvent(event);return event;};
    const result={window:win,layout,bound,load,context,createLayout,key}; realms.push(result);
    return result;
  }
  return {realm,tick,realms,storage,jobs};
}
module.exports={createDesktop};
