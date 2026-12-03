import { GridStack, GridItemHTMLElement } from '../src/gridstack';

describe('author normal production paths', () => {
  let root: GridStack;
  afterEach(() => { root?.destroy(); document.body.innerHTML = ''; });
  it('moves real widgets, keeps content listeners and resolves a collision', () => {
    const host = document.createElement('div'); document.body.append(host);
    root = GridStack.addGrid(host, {column: 4, mode: 'float', cellHeight: 50, children: [
      {id: 'a', x: 0, y: 0, w: 2, h: 1}, {id: 'b', x: 0, y: 2, w: 2, h: 1}
    ]})!;
    const a = root.engine.nodes.find(n => n.id === 'a')!.el!;
    const b = root.engine.nodes.find(n => n.id === 'b')!.el!;
    const input = document.createElement('input'); input.value = 'draft';
    a.querySelector('.grid-stack-item-content')!.append(input);
    let count = 0; input.addEventListener('change', () => count++);
    root.update(a, {y: 2});
    expect(a.gridstackNode!.y).toBe(2);
    expect(b.gridstackNode!.y).toBe(3);
    expect(a.getAttribute('gs-y')).toBe('2');
    expect(root.engine.nodes.every(n => n.grid === root && n.el!.parentElement === root.el)).toBe(true);
    expect(input.value).toBe('draft'); input.dispatchEvent(new Event('change'));
    expect(count).toBe(1);
    expect((root.save(false) as any[]).find(n => n.id === 'a').y).toBe(2);
    console.log('BASELINE_COLLISION a=2 b=3 input=draft listener=1');
  });
  it('reparents an existing widget between fixed nested grids without replacing its controls', () => {
    const host = document.createElement('div'); document.body.append(host);
    root = GridStack.addGrid(host, {column: 12, cellHeight: 50, children: [
      {id: 'left', x: 0, y: 0, w: 6, h: 4, subGridOpts: {column: 6, mode: 'float', children: [{id: 'leaf', w: 2, h: 1}]}},
      {id: 'right', x: 6, y: 0, w: 6, h: 4, subGridOpts: {column: 6, mode: 'float', children: []}}
    ]})!;
    const left = root.engine.nodes.find(n => n.id === 'left')!.subGrid!;
    const right = root.engine.nodes.find(n => n.id === 'right')!.subGrid!;
    const leaf = left.engine.nodes[0].el as GridItemHTMLElement;
    const input = document.createElement('input'); input.value = 'still edited';
    leaf.querySelector('.grid-stack-item-content')!.append(input);
    left.removeWidget(leaf, false);
    right.el.appendChild(leaf);
    right.makeWidget(leaf, {id: 'leaf', x: 1, y: 1, w: 2, h: 1});
    expect(left.engine.nodes.length).toBe(0);
    expect(right.engine.nodes.length).toBe(1);
    expect(right.engine.nodes[0].el).toBe(leaf);
    expect(leaf.gridstackNode!.grid).toBe(right);
    expect(leaf.parentElement).toBe(right.el);
    expect(input.value).toBe('still edited');
    expect((root.save(false) as any[]).find(n => n.id === 'right').subGridOpts.children[0].id).toBe('leaf');
    console.log('BASELINE_NESTED left=0 right=1 identity=true input=still-edited');
  });
});
