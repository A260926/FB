import test from 'node:test';
import assert from 'node:assert/strict';
import { h, render, Fragment, createPortal, createRef } from 'preact';
import { useState } from 'preact/hooks';
import { act } from 'preact/test-utils';
import { createDOM } from './dom.mjs';

test('upstream keyed Fragment preserves both DOM roots during reorder', () => {
  const {document,app} = createDOM();
  const group = (key) => h(Fragment,{key},h('button',{id:key},key),h('span',{id:key+'2'},key+'2'));
  render(h('section',null,group('a'),group('b')),app);
  const a = document.querySelector('#a'), a2 = document.querySelector('#a2');
  render(h('section',null,group('b'),group('a')),app);
  assert.equal(document.querySelector('#a'),a);
  assert.equal(document.querySelector('#a2'),a2);
  assert.deepEqual([...app.firstChild.children].map(n=>n.id),['b','b2','a','a2']);
  console.log('OBSERVED keyed Fragment reorders existing multiple DOM roots');
  render(null,app);
});

test('upstream child state updates root membership without parent rerender', () => {
  const {app} = createDOM();
  let update, parentRenders = 0;
  function Child() {
    const [count,set] = useState(1); update = set;
    return Array.from({length:count},(_,i)=>h('i',{key:i},String(i)));
  }
  function Parent() { parentRenders++; return h(Fragment,{key:'group'},h(Child)); }
  act(()=>render(h(Parent),app));
  assert.equal(app.childNodes.length,1);
  act(()=>update(3));
  assert.equal(app.childNodes.length,3);
  assert.equal(parentRenders,1);
  act(()=>update(0));
  assert.equal(app.childNodes.length,0);
  console.log('OBSERVED descendant-only state update changes Fragment DOM roots');
  act(()=>render(null,app));
});

test('upstream portal stays outside local range and normal refs/events work', () => {
  const {app,remote,Event} = createDOM();
  const ref = createRef(); let clicks = 0;
  render(h(Fragment,{key:'outer'},h('button',{id:'local',ref,onClick:()=>clicks++},'local'),
    createPortal(h('b',null,'remote'),remote),h('span',null,'tail')),app);
  assert.deepEqual([...app.children].map(n=>n.tagName),['BUTTON','SPAN']);
  assert.equal(remote.textContent,'remote');
  assert.equal(ref.current,app.firstChild);
  ref.current.dispatchEvent(new Event('click',{bubbles:true}));
  assert.equal(clicks,1);
  render(null,app);
  assert.equal(ref.current,null);
  assert.equal(remote.childNodes.length,0);
  console.log('OBSERVED core portal exclusion, native listener and DOM ref cleanup');
});
