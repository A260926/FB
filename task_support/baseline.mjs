import {render,newVNode,createPortal,linkEvent,Component,newComponentVNode,VNodeFlags as F} from './api.mjs';
const h=(tag,props,children,key)=>newVNode(F.HtmlElement,tag,null,children,props,key);
export async function run(a) {
  const root=document.createElement('div');const target=document.createElement('div');document.body.append(root,target);
  const log=[];let native=0;target.addEventListener('click',()=>native++);
  const view=(label,handler)=>h('section',{id:'source',onClick:()=>log.push('source')},createPortal(h('div',{onClick:()=>log.push('panel')},h('button',{id:'action',onClick:handler},label,'action')),target));
  const linked=linkEvent('old',(data,e)=>log.push(data+':'+e.currentTarget.id));
  render(view('Open',linked),root);
  const button=target.querySelector('button');a.equal(button.textContent,'Open');a.ok(!root.querySelector('button'));
  button.dispatchEvent(new MouseEvent('click',{bubbles:true,cancelable:true}));a.deepEqual(log,['old:action','panel']);a.equal(native,1);
  render(view('Ready',()=>log.push('new')),root);a.equal(target.querySelector('button'),button);a.equal(button.textContent,'Ready');
  log.length=0;button.dispatchEvent(new MouseEvent('click',{bubbles:true}));a.deepEqual(log,['new','panel']);
  const frame=document.createElement('iframe');document.body.append(frame);const foreign=frame.contentDocument;const host=foreign.createElement('div');foreign.body.append(host);
  render(h('section',null,createPortal(h('button',{id:'foreign'},'foreign DOM'),host)),root);
  a.equal(host.querySelector('button').ownerDocument,foreign);a.equal(host.textContent,'foreign DOM');
  render(null,root);a.equal(host.childNodes.length,0);
  let instance;
  class Counter extends Component {constructor(p,c){super(p,c);this.state={n:0};instance=this}render(){return h('span',null,String(this.state.n))}}
  render(newComponentVNode(F.ComponentClass|F.HasInvalidChildren,Counter),root);instance.setState({n:1});await Promise.resolve();await Promise.resolve();a.equal(root.textContent,'1');
  render(null,root);root.remove();target.remove();frame.remove();
  return ['physical-bubbling','linkEvent','keyed-patch','foreign-DOM','component-update','portal-cleanup'];
}
