import {h,o} from '../src/index.js';
import {root,computed,cleanup,transaction} from '../src/observable.js';
import {map} from '../src/map.js';
function eq(a,b,label){if(JSON.stringify(a)!==JSON.stringify(b))throw new Error(`${label}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);}
export function run(mount){
 const marks=[],a=o(1),b=o(2);let dispose,sum;
 root(d=>{dispose=d;sum=computed(()=>a()+b());});
 transaction(()=>{a(3);b(5);eq([a(),b(),sum()],[1,2,3],'deferred reads');});
 eq(sum(),8,'committed sum');dispose();marks.push('BASELINE_TRANSACTION 3->8');
 const first={id:'alpha'},second={id:'beta'},third={id:'gamma'},rows=o([first,second]),tick=o(0),events=[],starts=new Map();let stop;
 const list=h('section');
 root(d=>{stop=d;list.append(map(rows,item=>{
  starts.set(item.id,(starts.get(item.id)||0)+1);
  cleanup(()=>events.push(`parent:${item.id}`));
  computed(()=>{tick();cleanup(()=>events.push(`child:${item.id}`));});
  return [h('span',{'data-row':item.id},()=>`${item.id}:${tick()}`),h('b','!')];
 }));});
 mount.append(list);
 const alpha=list.querySelector('[data-row=alpha]'),beta=list.querySelector('[data-row=beta]');
 rows([first,second,third]);
 eq(list.querySelector('[data-row=alpha]')===alpha,true,'alpha identity');eq(list.querySelector('[data-row=beta]')===beta,true,'beta identity');
 eq([...list.querySelectorAll('span')].map(n=>n.dataset.row),['alpha','beta','gamma'],'append');eq([...starts.values()],[1,1,1],'factories');eq(events,[],'no disposal');
 marks.push('BASELINE_MAP_RANGE_IDENTITY alpha,beta,gamma');
 rows([first,third]);eq(events,['child:beta','parent:beta'],'remove cleanup');eq(beta.isConnected,false,'detach');
 tick(7);eq(alpha.textContent,'alpha:7','live DOM');eq(beta.textContent,'beta:0','disposed DOM');marks.push('BASELINE_REMOVE_CLEANUP child:beta,parent:beta');
 stop();const frozen=alpha.textContent;tick(9);eq(alpha.textContent,frozen,'root stops updates');eq(events.filter(e=>e==='parent:alpha').length,1,'release once');marks.push('BASELINE_ROOT_RELEASE_ONCE');
 return marks;
}
