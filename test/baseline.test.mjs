import test from 'node:test';
import assert from 'node:assert/strict';
import { h, ref, KeepAlive, Fragment, nextTick, onMounted, onUnmounted, onActivated, onDeactivated } from '../packages/runtime-core/src/index.ts';
import { render, nodeOps, serializeInner } from '../packages/runtime-test/src/index.ts';

test('normal single component KeepAlive preserves instance and local state', async () => {
  const selected = ref('A'), events = [], states = {}, root=nodeOps.createElement('root');
  let serial=0;
  const Panel = { props:['name'], setup(props) {
    const count=ref(++serial);states[props.name]=count;
    onMounted(()=>events.push(`mount:${props.name}`));
    onUnmounted(()=>events.push(`unmount:${props.name}`));
    onActivated(()=>events.push(`active:${props.name}`));
    onDeactivated(()=>events.push(`inactive:${props.name}`));
    return ()=>h('panel', `${props.name}:${count.value}`);
  }};
  const App={setup:()=>()=>h(KeepAlive,{max:2},{default:()=>h(Panel,{key:selected.value,name:selected.value})})};
  render(h(App),root);await nextTick();states.A.value=17;await nextTick();
  const original=root.children[0];selected.value='B';await nextTick();selected.value='A';await nextTick();
  assert.equal(serializeInner(root),'<panel>A:17</panel>');assert.equal(root.children[0],original);
  assert.equal(serial,2);assert.deepEqual(events.filter(e=>e==='mount:A'),['mount:A']);
  assert.ok(events.includes('inactive:A'));assert.equal(events.filter(e=>e==='active:A').length,2);
  render(null,root);await nextTick();assert.equal(events.filter(e=>e==='unmount:A').length,1);assert.equal(events.filter(e=>e==='unmount:B').length,1);
  console.log('NORMAL_COMPONENT_CACHE identity=preserved local=17 cleanup=once');
});

test('normal keyed Fragment patch preserves nodes while reordering children', async () => {
  const order=ref(['a','b']),root=nodeOps.createElement('root');
  const App={setup:()=>()=>h(Fragment,{key:'panel'},order.value.map(x=>h('item',{key:x},x)))};
  render(h(App),root);await nextTick();
  const a=root.children.find(n=>n.tag==='item'&&n.children[0]?.text==='a');
  order.value=['b','a'];await nextTick();
  assert.equal(serializeInner(root),'<item>b</item><item>a</item>');
  assert.equal(root.children.filter(n=>n.tag==='item')[1],a);
  render(null,root);assert.equal(root.children.length,0);
  console.log('NORMAL_FRAGMENT_PATCH reordered=b,a node_identity=preserved');
});
