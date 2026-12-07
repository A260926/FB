import vm from 'node:vm';import {readFileSync} from 'node:fs';import {BroadcastChannel} from 'node:worker_threads';
export function loadSysend(channelNamespace='deskdocs') {
  const channels=[],timers=new Set(),listeners=new Map(),storage=new Map();
  const localStorage={getItem:k=>storage.get(k)??null,setItem:(k,v)=>storage.set(k,String(v)),removeItem:k=>storage.delete(k)};
  const addEventListener=(n,fn)=>{if(!listeners.has(n))listeners.set(n,new Set());listeners.get(n).add(fn);};
  const document={readyState:'complete',hidden:false,referrer:'',querySelectorAll:()=>[],addEventListener,removeEventListener(n,f){listeners.get(n)?.delete(f);}};
  class Channel {constructor(name){this.name=name;this.native=new BroadcastChannel(channelNamespace+':'+name);channels.push(this);}postMessage(data){this.native.postMessage(data);}addEventListener(name,fn){this.native.addEventListener(name,event=>fn({data:event.data,target:this}));}close(){this.native.close();}}
  const win={URL,BroadcastChannel:Channel,localStorage,document,location:new URL('http://localhost/'),origin:'http://localhost',addEventListener};win.window=win;win.self=win;win.top=win;win.parent=win;
  const timeout=(fn,ms,...args)=>{const t=setTimeout(()=>{timers.delete(t);fn(...args);},ms);timers.add(t);return t;};
  const context=vm.createContext({window:win,self:win,document,localStorage,URL,performance,console,addEventListener,setTimeout:timeout,clearTimeout(t){clearTimeout(t);timers.delete(t);}});
  vm.runInContext(readFileSync(new URL('../vendor/sysend.js',import.meta.url),'utf8'),context);
  return {sysend:win.sysend,close(){for(const t of timers)clearTimeout(t);for(const c of channels)c.close();listeners.clear();}};
}
