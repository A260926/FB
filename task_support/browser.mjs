// Minimal controlled browser boundary; not a complete DOM implementation.
export const flush=async()=>{for(let i=0;i<25;i++)await new Promise(r=>setImmediate(r));};
export function deferred(){let resolve,reject;const promise=new Promise((a,b)=>{resolve=a;reject=b;});return {promise,resolve,reject};}
class Element extends EventTarget {
 constructor(){super();this.classList={values:new Set(),add(x){this.values.add(x);},remove(x){this.values.delete(x);},contains(x){return this.values.has(x);}};this.children=[];this.value='';this.textContent='';this.innerHTML='';this.checked=false;this.disabled=false;this.href='';}
 appendChild(e){this.children.push(e);return e;}
}
export function browser(){
 const elements=new Map();const el=s=>{if(!elements.has(s))elements.set(s,new Element());return elements.get(s);};
 const doc=new EventTarget();doc.visibilityState='visible';doc.querySelector=el;doc.createElement=()=>new Element();
 const win=new EventTarget();win.location={search:''};win.atob=globalThis.atob;win.btoa=globalThis.btoa;win.PushManager=class {};win.PushManager.supportedContentEncodings=['aes128gcm'];
 const calls={subscribe:0,unsubscribe:0,get:0,prompt:0,register:0,requests:[]};
 let current=null;const manager={getSubscription:async()=>{calls.get++;return current;},subscribe:async()=>{calls.subscribe++;current=subscription('https://push.invalid/new');return current;}};
 const registration={pushManager:manager};const sw=new EventTarget();sw.ready=Promise.resolve(registration);sw.register=async()=>{calls.register++;return registration;};
 const permission=new EventTarget();permission.state='granted';
 const notification={permission:'granted',requestPermission(cb){calls.prompt++;cb(notification.permission);}};
 const nav={serviceWorker:sw,permissions:{query:async()=>permission}};
 function subscription(endpoint){return {endpoint,toJSON(){return {endpoint,keys:{auth:'AA',p256dh:'BB'}};},async unsubscribe(){calls.unsubscribe++;current=null;return true;}};}
 Object.defineProperty(globalThis,'navigator',{value:nav,configurable:true});
 Object.assign(globalThis,{window:win,document:doc,Notification:notification,PushManager:win.PushManager,ServiceWorkerRegistration:class {showNotification(){}}});
 return {win,doc,nav,notification,permission,manager,registration,calls,el,subscription,setSubscription(s){current=s;},setPermission(p){notification.permission=p;permission.state=p;permission.dispatchEvent(new Event('change'));},async load(){const {EncryptionFactory}=await import('../frontend/scripts/encryption/encryption-factory.js');EncryptionFactory.generateHelper=()=>({async getRequestDetails(s,p){calls.requests.push({s,p});return {endpoint:s?.endpoint,headers:{'content-encoding':'aes128gcm'},body:'demo'};}});await import('../frontend/scripts/app-controller.js');win.onload();await flush();}};
}
