import * as robot from '../machine.js';
import '../debug.js';
const {createMachine,state,transition,reduce,invoke,interpret}=robot;
const flush=async()=>{for(let i=0;i<10;i++)await new Promise(resolve=>setImmediate(resolve));};
const deferred=()=>{let resolve,reject;const promise=new Promise((a,b)=>{resolve=a;reject=b;});return {promise,resolve,reject};};
export default {
 async single_child(c){
  const child=createMachine({working:state(transition('finish','ready',reduce((ctx,e)=>({...ctx,result:e.result})))),ready:state()},ctx=>({...ctx}));
  const parent=createMachine({preparing:invoke(child,transition('done','ready',reduce((ctx,e)=>({...ctx,childResult:e.data.result})))),ready:state()},ctx=>({...ctx}));
  const seen=[];const s=interpret(parent,v=>seen.push(v.machine.current),{label:'preview'});
  c.equal(s.machine.current,'preparing');c.equal(s.child.machine.current,'working');c.equal(s.child.context.label,'preview');
  s.child.send({type:'finish',result:'pixels'});
  c.equal(s.machine.current,'ready');c.equal(s.context.childResult,'pixels');c.equal(s.child,undefined);c.ok(seen.includes('ready'));
 },
 async promise_departure(c){
  const work=deferred(),seen=[];
  const parent=createMachine({waiting:invoke(()=>work.promise,transition('done','ready'),transition('error','failed'),transition('cancel','idle')),idle:state(),ready:state(),failed:state()});
  const s=interpret(parent,v=>seen.push(v.machine.current));
  c.equal(s.machine.current,'waiting');s.send('cancel');c.equal(s.machine.current,'idle');
  work.resolve('late');await flush();c.equal(s.machine.current,'idle');c.deepEqual(seen,['idle']);
 },
 async parallel_gap(c){
  c.equal(typeof robot.parallel,'undefined');
  const child=createMachine({active:state(transition('finish','ready')),ready:state()});
  const parent=createMachine({active:invoke(child,transition('done','ready')),ready:state()});
  const s=interpret(parent,()=>{});
  c.ok(s.child);c.equal(s.children,undefined);
  c.throws(()=>createMachine({active:state(transition('go','missing'))}),/unknown state/);
  console.log('CURRENT_GAP one child slot; no parallel state descriptor or named child routing');
 }
};
