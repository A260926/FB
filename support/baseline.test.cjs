const test = require('node:test');
const assert = require('node:assert/strict');
const { tree } = require('./tree.cjs');
const plain = value => JSON.parse(JSON.stringify(value));
test('existing loaded-tree reparent keeps model identity, ancestry and selection', async () => {
  const x = await tree([
    { id: 'p', text: 'P', state: { opened: true }, children: [
      { id: 'a', text: 'A', children: [{ id: 'a1', text: 'A1' }] }, { id: 'b', text: 'B' }] },
    { id: 'q', text: 'Q', state: { opened: true }, children: [{ id: 'c', text: 'C' }] }
  ]);
  try {
    const t = x.instance, a = t.get_node('a');
    t.select_node('a');
    assert.equal(t.move_node('a', 'q', 0), 'a');
    assert.equal(t.get_node('a'), a);
    assert.deepEqual(plain(t.get_node('p').children), ['b']);
    assert.deepEqual(plain(t.get_node('q').children), ['a', 'c']);
    assert.deepEqual(plain(t.get_node('a1').parents), ['a', 'q', '#']);
    assert.equal(t.is_selected('a'), true);
    assert.equal(t.get_node('a', true).parent().closest('li').attr('id'), 'q');
    assert.equal(t.get_node('a', true).children('.jstree-anchor').attr('aria-selected'), 'true');
    console.log('normal: cross-parent model, DOM, ancestry and selection agree');
  } finally { x.close(); }
});
test('existing unique and type rules reject individual moves without changing siblings', async () => {
  const x = await tree([
    { id:'p', text:'P', children:[{id:'a',text:'same'},{id:'b',text:'different'}] },
    { id:'q', text:'Q',type:'one', children:[{id:'c',text:'same'}] },
    { id:'r', text:'R', children:[{id:'d',text:'same'}] }
  ], {types: {default:{}, one:{max_children:1}}});
  try {
    const t=x.instance;
    assert.equal(t.move_node('b','q','last'),false);
    assert.equal(t.last_error().plugin,'types');
    assert.equal(t.move_node('a','r','last'),false);
    assert.equal(t.last_error().plugin,'unique');
    assert.deepEqual(plain(t.get_node('p').children),['a','b']);
    assert.deepEqual(plain(t.get_node('q').children),['c']);
    assert.deepEqual(plain(t.get_node('r').children),['d']);
    console.log('normal: unique name and type capacity checks remain active');
  } finally {x.close();}
});
test('existing DOM reflects opened/hidden rows',async()=>{
  const x=await tree([{id:'p',text:'P',state:{opened:true},children:[{id:'a',text:'A'},{id:'b',text:'B'}]},{id:'q',text:'Q',children:[{id:'c',text:'C'}]}]);
  try {
    const t=x.instance;
    t.hide_node('b');
    assert.equal(t.get_node('p',true).children('.jstree-anchor').attr('aria-expanded'),'true');
    assert.equal(t.get_node('b',true).hasClass('jstree-hidden'),true);
    assert.equal(t.get_node('c',true).length,0);
    console.log('scope: opened and hidden DOM states observed; batch visible-row API:', typeof t.move_nodes_before);
  } finally{x.close();}
});
