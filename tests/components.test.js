// Behavioral tests for the stateful component layer and the recursive
// directory. Runs under the fixed Happy DOM runtime via tools/worker.mjs and
// under the Chrome replay via test_support/runner.js. Every assertion goes
// through the supplied check(condition, message); nothing is skipped.
import { component, mount } from '../components.js';
import { h, text } from '../vendor/superfine/index.js';
import { mountDirectory, fixture } from '../app/tree.js';

const microTicks = (n = 4) => new Promise((resolve) => {
  let left = n;
  const step = () => (--left > 0 ? queueMicrotask(step) : resolve());
  queueMicrotask(step);
});
const orderOf = (element) =>
  Array.from(element.children).map((el) =>
    el.getAttribute('data-plain') || el.getAttribute('data-chip')
    || el.getAttribute('data-item') || el.getAttribute('data-node'));

export async function run(check) {
  const hosts = [];
  function newHost(tag = 'main') {
    const host = document.createElement(tag);
    document.body.appendChild(host);
    hosts.push(host);
    return host;
  }
  function cleanup() {
    while (hosts.length) {
      const host = hosts.pop();
      try { host.remove(); } catch { /* already detached */ }
    }
  }

  // -------------------------------------------------------------------------
  // 1. component() descriptor shape and mount() handle
  // -------------------------------------------------------------------------
  {
    const Type = function Demo() { return (props) => h('p', { 'data-demo': props.id }, text(props.label)); };
    const desc = component(Type, 'k1', { id: 'x', label: 'hi' });
    check(desc.Type === Type && desc.key === 'k1', 'component() keeps Type and key');
    check(desc.props && desc.props.id === 'x' && desc.props.label === 'hi', 'component() keeps props');

    let threw = false;
    try { component(Type, '', {}); } catch { threw = true; }
    check(threw, 'component() rejects an empty key');
    threw = false;
    try { component(null, 'k', {}); } catch { threw = true; }
    check(threw, 'component() rejects a non-function Type');

    const host = newHost();
    const app = mount(host, desc);
    check(typeof app.update === 'function' && typeof app.flush === 'function' && typeof app.unmount === 'function',
      'mount() returns update/flush/unmount');
    const flushPromise = app.flush();
    check(flushPromise && typeof flushPromise.then === 'function', 'flush() returns a Promise');
    await flushPromise;
    const p = host.querySelector('[data-demo="x"]');
    check(!!p && p.tagName === 'P' && p.textContent === 'hi', 'mount renders the component root with props');
    app.unmount();
    check(host.childNodes.length === 0, 'unmount empties the host');
  }

  // -------------------------------------------------------------------------
  // 2. Type(ctx) setup runs once; render receives latest props
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    let setups = 0;
    let renders = 0;
    function Counter(ctx) {
      setups += 1;
      return (props) => {
        renders += 1;
        return h('span', { 'data-counter': props.id }, text(props.value));
      };
    }
    const app = mount(host, component(Counter, 'c', { id: 'c', value: 'one' }));
    await app.flush();
    check(setups === 1, 'root Type setup executes exactly once');
    check(host.querySelector('[data-counter="c"]').textContent === 'one', 'first render uses initial props');
    app.update(component(Counter, 'c', { id: 'c', value: 'two' }));
    await app.flush();
    check(setups === 1, 'root update reuses the instance (setup not re-run)');
    check(host.querySelector('[data-counter="c"]').textContent === 'two', 'render receives latest props');
    app.update(component(Counter, 'c', { id: 'c', value: 'three' }));
    await app.flush();
    check(renders === 3, 'each scheduled root refresh renders once');
    app.unmount();
    check(host.childNodes.length === 0, 'counter host cleared after unmount');
  }

  // -------------------------------------------------------------------------
  // 3. Coalesced invalidation and sibling isolation
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const renderCounts = new Map();
    const controls = new Map();
    function Row(ctx) {
      let local = 0;
      return (props) => {
        controls.set(props.id, () => { local += 1; ctx.invalidate(); });
        renderCounts.set(props.id, (renderCounts.get(props.id) || 0) + 1);
        return h('div', { 'data-row': props.id }, [
          h('span', { 'data-row-text': props.id }, text(props.id + '=' + local)),
        ]);
      };
    }
    function List() {
      return () => h('section', {}, [
        component(Row, 'a', { id: 'a' }),
        component(Row, 'b', { id: 'b' }),
      ]);
    }
    const app = mount(host, component(List, 'list', {}));
    await app.flush();
    check(renderCounts.get('a') === 1 && renderCounts.get('b') === 1, 'both rows render once initially');
    const bBefore = renderCounts.get('b');
    controls.get('a')();
    controls.get('a')();
    controls.get('a')();
    await app.flush();
    check(renderCounts.get('a') === 2, 'a batch of invalidates coalesces to one extra render');
    check(renderCounts.get('b') === bBefore, 'invalidating one row does not render its sibling');
    check(host.querySelector('[data-row-text="a"]').textContent === 'a=3', 'coalesced render sees the latest local state');
    app.unmount();
  }

  // -------------------------------------------------------------------------
  // 4. Microtask auto-flush without an explicit flush()
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const controls = {};
    function Auto(ctx) {
      let n = 0;
      controls.bump = () => { n += 1; ctx.invalidate(); };
      return () => h('div', { 'data-auto': '1' }, text('n=' + n));
    }
    const app = mount(host, component(Auto, 'auto', {}));
    await app.flush();
    controls.bump();
    controls.bump();
    await microTicks(4);
    check(host.querySelector('[data-auto="1"]').textContent === 'n=2', 'invalidates auto-flush in microtasks');
    app.unmount();
  }

  // -------------------------------------------------------------------------
  // 5. Keyed reorder preserves state and existing DOM
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const state = new Map();
    function Item(ctx) {
      return (props) => {
        if (!state.has(props.id)) state.set(props.id, { clicks: 0 });
        const s = state.get(props.id);
        return h('li', { 'data-item': props.id, onclick: () => { s.clicks += 1; ctx.invalidate(); } },
          text(props.id + ':' + s.clicks));
      };
    }
    function Board() {
      return (props) => h('ul', { 'data-board': '1' }, props.ids.map((id) => component(Item, id, { id })));
    }
    const app = mount(host, component(Board, 'board', { ids: ['x', 'y', 'z'] }));
    await app.flush();
    const yNode = host.querySelector('[data-item="y"]');
    check(!!yNode, 'keyed items render');
    yNode.click();
    await app.flush();
    check(host.querySelector('[data-item="y"]').textContent === 'y:1', 'local state updates after click');
    const yAfterClick = host.querySelector('[data-item="y"]');

    app.update(component(Board, 'board', { ids: ['z', 'x', 'y'] }));
    await app.flush();
    const ul = host.querySelector('[data-board="1"]');
    check(JSON.stringify(orderOf(ul)) === JSON.stringify(['z', 'x', 'y']),
      'keyed reorder moves DOM nodes: ' + orderOf(ul).join(','));
    check(host.querySelector('[data-item="y"]') === yAfterClick, 'reorder preserves the existing component DOM node');
    check(host.querySelector('[data-item="y"]').textContent === 'y:1', 'reorder preserves instance state');
    host.querySelector('[data-item="y"]').click();
    await app.flush();
    check(host.querySelector('[data-item="y"]').textContent === 'y:2', 'preserved state still mutates after reorder');
    app.unmount();
  }

  // -------------------------------------------------------------------------
  // 6. Type/key identity changes unmount and remount
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const host2 = newHost();
    const events = [];
    function A(ctx) {
      ctx.onDispose(() => events.push('dispose-A'));
      return () => h('div', { 'data-kind': 'A' }, text('A'));
    }
    function B(ctx) {
      ctx.onDispose(() => events.push('dispose-B'));
      return () => h('div', { 'data-kind': 'B' }, text('B'));
    }
    function Box() {
      return (props) => h('div', {}, [component(props.Type, 'same-key', {})]);
    }
    const app = mount(host, component(Box, 'box', { Type: A }));
    await app.flush();
    check(!!host.querySelector('[data-kind="A"]'), 'type A mounted at key same-key');
    app.update(component(Box, 'box', { Type: B }));
    await app.flush();
    check(!!host.querySelector('[data-kind="B"]') && !host.querySelector('[data-kind="A"]'),
      'changing Type at the same key unmounts the old type and mounts the new one');
    check(events.filter((e) => e === 'dispose-A').length === 1, 'old Type disposer runs once on type change');
    check(events.filter((e) => e === 'dispose-B').length === 0, 'new Type not disposed yet');
    app.unmount();
    check(events.filter((e) => e === 'dispose-B').length === 1, 'unmount runs the current Type disposer once');

    function Keys() {
      return (props) => h('div', {}, [component(A, props.key, {})]);
    }
    const app2 = mount(host2, component(Keys, 'keys', { key: 'k1' }));
    await app2.flush();
    app2.update(component(Keys, 'keys', { key: 'k2' }));
    await app2.flush();
    check(events.filter((e) => e === 'dispose-A').length === 2, 'changing key recursively unmounts the old instance');
    check(!!host2.querySelector('[data-kind="A"]'), 'new key instance mounted');
    app2.unmount();
    check(events.filter((e) => e === 'dispose-A').length === 3, 'unmount of the new key runs its disposer');
    check(host2.childNodes.length === 0, 'key-change host cleared');
  }

  // -------------------------------------------------------------------------
  // 7. Same key in different parent lists is independent
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const disposals = [];
    function Shared(ctx) {
      let n = 0;
      ctx.onDispose(() => disposals.push('shared'));
      return (props) => h('em', { 'data-shared': props.parent }, text('shared:' + (++n)));
    }
    function Parent() {
      return (props) => h('section', { 'data-parent': props.name }, [component(Shared, 'dup', { parent: props.name })]);
    }
    function Twins() {
      return () => h('div', {}, [
        component(Parent, 'p1', { name: 'one' }),
        component(Parent, 'p2', { name: 'two' }),
      ]);
    }
    const app = mount(host, component(Twins, 'twins', {}));
    await app.flush();
    check(host.querySelector('[data-shared="one"]').textContent === 'shared:1', 'first parent keyed instance renders');
    check(host.querySelector('[data-shared="two"]').textContent === 'shared:1', 'same key in another list is a separate instance');
    app.unmount();
    check(disposals.length === 2, 'both same-key instances dispose independently');
    check(host.childNodes.length === 0, 'twins host cleared');
  }

  // -------------------------------------------------------------------------
  // 8. Plain elements and components mix; plain keyed adjustment survives
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    function Chip() {
      return (props) => h('b', { 'data-chip': props.id }, text('chip-' + props.id));
    }
    const normalOrder = [
      h('span', { key: 'p1', 'data-plain': 'p1' }, text('plain-1')),
      component(Chip, 'c1', { id: 'c1' }),
      h('span', { key: 'p2', 'data-plain': 'p2' }, text('plain-2')),
      component(Chip, 'c2', { id: 'c2' }),
    ];
    const reversedOrder = [
      component(Chip, 'c2', { id: 'c2' }),
      h('span', { key: 'p2', 'data-plain': 'p2' }, text('plain-2')),
      component(Chip, 'c1', { id: 'c1' }),
      h('span', { key: 'p1', 'data-plain': 'p1' }, text('plain-1')),
    ];
    function Mix() {
      return (props) => h('div', { 'data-mix': '1' }, props.reversed ? reversedOrder : normalOrder);
    }
    const app = mount(host, component(Mix, 'mix', { reversed: false }));
    await app.flush();
    const mix = host.querySelector('[data-mix="1"]');
    check(JSON.stringify(orderOf(mix)) === JSON.stringify(['p1', 'c1', 'p2', 'c2']),
      'mixed list renders in source order: ' + orderOf(mix).join(','));
    check(mix.children.length === 4, 'mixed list has four direct children (no wrapper elements)');
    const plainP1 = mix.querySelector('[data-plain="p1"]');
    const plainP2 = mix.querySelector('[data-plain="p2"]');
    check(!!plainP1 && !!plainP2, 'keyed plain elements render');

    app.update(component(Mix, 'mix', { reversed: true }));
    await app.flush();
    const mix2 = host.querySelector('[data-mix="1"]');
    check(JSON.stringify(orderOf(mix2)) === JSON.stringify(['c2', 'p2', 'c1', 'p1']),
      'mixed keyed reorder: ' + orderOf(mix2).join(','));
    check(mix2.querySelector('[data-plain="p1"]') === plainP1, 'plain keyed node identity retained through reorder');
    check(mix2.querySelector('[data-plain="p2"]') === plainP2, 'plain keyed node identity retained through reorder');
    app.unmount();
    check(host.childNodes.length === 0, 'mixed host cleared');

    // Superfine event listener chain still works on plain elements inside a
    // component tree, including across a refresh triggered by the handler.
    const host2 = newHost();
    let clicks = 0;
    function Clicker(ctx) {
      let n = 0;
      return () => h('div', {}, [h('button', {
        'data-click': 'me',
        onclick: () => { clicks += 1; n += 1; ctx.invalidate(); },
      }, text('go-' + n))]);
    }
    const app2 = mount(host2, component(Clicker, 'clicker', {}));
    await app2.flush();
    host2.querySelector('[data-click="me"]').click();
    check(clicks === 1, 'Superfine onclick listener dispatches inside component tree');
    await app2.flush();
    check(host2.querySelector('[data-click="me"]').textContent === 'go-1', 'click-driven refresh re-renders via patch chain');
    host2.querySelector('[data-click="me"]').click();
    check(clicks === 2, 'listener stays wired across refreshes');
    app2.unmount();
  }

  // -------------------------------------------------------------------------
  // 9. Parent + child invalidated together: parent first, no double render,
  //    removed child is cancelled and cannot resurrect
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const log = [];
    const controls = {};
    const counts = new Map();
    const disposed = [];
    function Child(ctx) {
      ctx.onDispose(() => disposed.push('child'));
      controls.childInvalidate = ctx.invalidate;
      return () => {
        counts.set('child', (counts.get('child') || 0) + 1);
        log.push('child-render');
        return h('em', { 'data-probe': 'child' }, text('child'));
      };
    }
    function Parent(ctx) {
      ctx.onDispose(() => disposed.push('parent'));
      controls.parentInvalidate = ctx.invalidate;
      return (props) => {
        counts.set('parent', (counts.get('parent') || 0) + 1);
        log.push('parent-render');
        return h('div', { 'data-probe': 'parent' }, props.show ? [component(Child, 'child', {})] : []);
      };
    }
    function Root() {
      return (props) => h('div', {}, [component(Parent, 'parent', { show: props.show })]);
    }
    const app = mount(host, component(Root, 'root', { show: true }));
    await app.flush();
    check(counts.get('parent') === 1 && counts.get('child') === 1, 'parent and child render initially');
    log.length = 0;

    controls.parentInvalidate();
    controls.childInvalidate();
    await app.flush();
    check(log[0] === 'parent-render', 'when both are dirty the parent renders first');
    check(counts.get('parent') === 2, 'parent rendered once for the batch');
    check(counts.get('child') === 2, 'surviving child refreshed by parent renders only once (no stale queue repeat)');
    check(host.querySelector('[data-probe="child"]') !== null, 'surviving child stays mounted');

    // Remove the child while its invalidate is queued.
    const lateChildInvalidate = controls.childInvalidate;
    lateChildInvalidate();
    app.update(component(Root, 'root', { show: false }));
    await app.flush();
    check(disposed.filter((d) => d === 'child').length === 1, 'removed child is recursively disposed');
    check(!host.querySelector('[data-probe="child"]'), 'removed child DOM is gone');
    lateChildInvalidate();
    await app.flush();
    check(!host.querySelector('[data-probe="child"]'), 'stale invalidate after removal cannot resurrect the child');
    app.unmount();
    check(host.childNodes.length === 0, 'unmount clears host');
    check(disposed.filter((d) => d === 'parent').length === 1, 'parent disposer runs exactly once on unmount');
    check(disposed.filter((d) => d === 'child').length === 1, 'child disposer still exactly once');
    lateChildInvalidate();
    await app.flush();
    check(host.childNodes.length === 0, 'invalidate after full unmount is a no-op');
  }

  // -------------------------------------------------------------------------
  // 10. Invalidations produced during render move to later rounds until empty
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const api = {};
    let renders = 0;
    function Chain(ctx) {
      let extra = 0;
      api.bump = () => ctx.invalidate();
      return () => {
        renders += 1;
        if (extra < 1) {
          extra += 1;
          ctx.invalidate(); // produced during this render -> next round
        }
        return h('div', { 'data-chain': '1' }, text('r' + renders));
      };
    }
    const app = mount(host, component(Chain, 'chain', {}));
    await app.flush(); // drains the initial render plus its scheduled follow-up
    check(renders === 2, 'invalidations raised during rendering are processed in a later round: renders=' + renders);
    check(host.querySelector('[data-chain="1"]').textContent === 'r2', 'later round committed the new output');
    api.bump();
    await app.flush();
    check(renders === 3, 'a later external invalidate renders one more time (its self-chain already spent)');
    check(host.querySelector('[data-chain="1"]').textContent === 'r3', 'final chained output committed');
    app.unmount();
  }

  // -------------------------------------------------------------------------
  // 11. Component root can change tag; ancestors still find the new root
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const api = {};
    const disposals = [];
    function TagChanger(ctx) {
      let count = 0;
      ctx.onDispose(() => disposals.push('tag'));
      api.bump = () => { count += 1; ctx.invalidate(); };
      return () => h(count > 0 ? 'article' : 'section', { 'data-tag': 'probe' }, [
        h('span', {}, text('c' + count)),
      ]);
    }
    function Wrapper() {
      return () => h('div', { 'data-wrap': '1' }, [component(TagChanger, 'tag', {})]);
    }
    const app = mount(host, component(Wrapper, 'wrap', {}));
    await app.flush();
    const oldRoot = host.querySelector('[data-tag="probe"]');
    check(oldRoot.tagName === 'SECTION', 'starts as section root');
    api.bump();
    await app.flush();
    const newRoot = host.querySelector('[data-tag="probe"]');
    check(newRoot.tagName === 'ARTICLE' && newRoot.textContent === 'c1', 'local refresh changes root tag and content');
    check(!host.querySelector('section[data-tag="probe"]'), 'old root element removed');
    check(newRoot !== oldRoot, 'tag change produces a new root node');

    // Ancestor update must locate the new root.
    app.update(component(Wrapper, 'wrap', { tick: 1 }));
    await app.flush();
    check(host.querySelector('[data-tag="probe"]') === newRoot, 'ancestor props update keeps the new root node');
    api.bump();
    await app.flush();
    check(host.querySelector('[data-tag="probe"]').tagName === 'ARTICLE'
      && host.querySelector('[data-tag="probe"]').textContent === 'c2', 'further local refresh patches the new root');
    app.unmount();
    check(host.childNodes.length === 0, 'unmount removes the changed-tag root');
    check(disposals.length === 1, 'disposer runs once despite root tag changes');
  }

  // -------------------------------------------------------------------------
  // 12. flush() settles cascaded batches; concurrent flush calls all resolve
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const api = {};
    let renders = 0;
    function Batch(ctx) {
      api.invalidate = ctx.invalidate;
      return () => { renders += 1; return h('p', { 'data-batch': '1' }, text('r' + renders)); };
    }
    const app = mount(host, component(Batch, 'batch', {}));
    await app.flush();
    const f1 = app.flush();
    const f2 = app.flush();
    api.invalidate();
    const f3 = app.flush();
    await Promise.all([f1, f2, f3]);
    check(renders === 2 && host.querySelector('[data-batch="1"]').textContent === 'r2',
      'flush promises resolve after the accumulated refresh');
    await app.flush();
    check(renders === 2, 'flush with no pending work does not render');
    app.unmount();
  }

  // -------------------------------------------------------------------------
  // 13. mountDirectory: markers, initial expansion, isolated refresh counts
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const dir = mountDirectory(host, fixture());
    await dir.flush();
    check(typeof dir.update === 'function' && typeof dir.flush === 'function' && typeof dir.unmount === 'function',
      'mountDirectory returns update/flush/unmount');
    check(host.querySelectorAll('[data-node]').length === 4, 'initial fixture renders four directory nodes');
    check(!!host.querySelector('[data-toggle="root"]') && !!host.querySelector('[data-toggle="docs"]')
      && !!host.querySelector('[data-toggle="assets"]') && !!host.querySelector('[data-toggle="draft"]'),
      'every node keeps its data-toggle marker');
    check(host.querySelectorAll('[data-count]').length === 4, 'every node keeps its data-count marker');
    check(!!host.querySelector('[data-node="draft"]'), 'root and docs are initially expanded so draft is visible');
    const countOf = (id) => Number(host.querySelector('[data-count="' + id + '"]').textContent);
    check(countOf('root') === 1 && countOf('docs') === 1 && countOf('draft') === 1 && countOf('assets') === 1,
      'each node renders once initially (root=' + countOf('root') + ', docs=' + countOf('docs') + ')');

    const rootCount = countOf('root');
    const assetsCount = countOf('assets');
    const docsSection = host.querySelector('[data-node="docs"]');
    host.querySelector('[data-toggle="docs"]').click();
    await dir.flush();
    check(!host.querySelector('[data-node="draft"]'), 'clicking docs collapses its subtree');
    check(countOf('docs') === 2, 'docs render count increments on its own toggle');
    check(countOf('root') === rootCount && countOf('assets') === assetsCount,
      'toggling one node does not re-render ancestors or siblings (root=' + countOf('root')
        + ', assets=' + countOf('assets') + ')');
    check(host.querySelector('[data-node="docs"]') === docsSection, 'docs root element is patched in place');

    host.querySelector('[data-toggle="docs"]').click();
    await dir.flush();
    check(!!host.querySelector('[data-node="draft"]'), 're-expanding docs mounts draft again');
    check(countOf('docs') === 3, 'docs toggle count increments per refresh');

    // Toggling the root refreshes only the root component; its own count moves
    // and the root render mounts/unmounts the child subtrees.
    host.querySelector('[data-toggle="root"]').click();
    await dir.flush();
    check(!host.querySelector('[data-node="docs"]') && !host.querySelector('[data-node="assets"]'),
      'collapsing root hides the tree');
    check(countOf('root') === rootCount + 1, 'root render count increments on its own toggle');
    host.querySelector('[data-toggle="root"]').click();
    await dir.flush();
    check(!!host.querySelector('[data-node="docs"]') && !!host.querySelector('[data-node="assets"]'),
      're-expanding root renders the initial tree again');
    dir.unmount();
    check(host.childNodes.length === 0, 'mountDirectory unmount clears the host');
  }

  // -------------------------------------------------------------------------
  // 14. mountDirectory update: sibling reversal keeps state and DOM identity
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const dir = mountDirectory(host, fixture());
    await dir.flush();
    host.querySelector('[data-toggle="docs"]').click();
    await dir.flush();
    const docsNode = host.querySelector('[data-node="docs"]');
    const assetsNode = host.querySelector('[data-node="assets"]');
    check(!host.querySelector('[data-node="draft"]'), 'docs collapsed before reversal');

    const reordered = fixture();
    reordered.children.reverse(); // [assets, docs]
    dir.update(reordered);
    await dir.flush();
    const rootChildren = host.querySelector('[data-children="root"]');
    check(JSON.stringify(orderOf(rootChildren)) === JSON.stringify(['assets', 'docs']),
      'sibling reversal reorders directory sections: ' + orderOf(rootChildren).join(','));
    check(host.querySelector('[data-node="docs"]') === docsNode, 'reversal preserves docs DOM node/state');
    check(host.querySelector('[data-node="assets"]') === assetsNode, 'reversal preserves assets DOM node');
    check(!host.querySelector('[data-node="draft"]'), 'collapsed docs keeps its expansion state across data update');
    check(!!host.querySelector('[data-toggle="docs"]'), 'markers survive the update');
    dir.unmount();
  }

  // -------------------------------------------------------------------------
  // 15. mountDirectory with a deep tree: deep toggle isolates counts
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const deep = {
      id: 'root', label: 'root', children: [{
        id: 'docs', label: 'docs', children: [{
          id: 'guide', label: 'guide', children: [{ id: 'chapter', label: 'chapter', children: [] }],
        }],
      }],
    };
    const dir = mountDirectory(host, deep);
    await dir.flush();
    check(!!host.querySelector('[data-node="guide"]'), 'root+docs open reveals the third level');
    check(!host.querySelector('[data-node="chapter"]'), 'fourth level starts collapsed');
    const before = {
      root: Number(host.querySelector('[data-count="root"]').textContent),
      docs: Number(host.querySelector('[data-count="docs"]').textContent),
      guide: Number(host.querySelector('[data-count="guide"]').textContent),
    };
    host.querySelector('[data-toggle="guide"]').click();
    await dir.flush();
    check(!!host.querySelector('[data-node="chapter"]'), 'deep expansion reveals the fourth level');
    check(Number(host.querySelector('[data-count="guide"]').textContent) === before.guide + 1,
      'deep node count increments only for itself');
    check(Number(host.querySelector('[data-count="root"]').textContent) === before.root, 'deep toggle skips root render');
    check(Number(host.querySelector('[data-count="docs"]').textContent) === before.docs, 'deep toggle skips docs render');
    const chapterBefore = Number(host.querySelector('[data-count="chapter"]').textContent);
    host.querySelector('[data-toggle="chapter"]').click();
    await dir.flush();
    check(Number(host.querySelector('[data-count="chapter"]').textContent) === chapterBefore + 1,
      'leaf deep node refreshes independently');
    dir.unmount();
  }

  // -------------------------------------------------------------------------
  // 16. mountDirectory deletion of a branch while a child refresh is pending
  // -------------------------------------------------------------------------
  {
    const host = newHost();
    const data = {
      id: 'root', label: 'root', children: [
        { id: 'docs', label: 'docs', children: [] },
        { id: 'scratch', label: 'scratch', children: [{ id: 'tmp', label: 'tmp', children: [] }] },
      ],
    };
    const dir = mountDirectory(host, data);
    await dir.flush();
    host.querySelector('[data-toggle="scratch"]').click();
    await dir.flush();
    check(!!host.querySelector('[data-node="tmp"]'), 'scratch expanded shows tmp');
    // Queue a refresh on tmp, then synchronously delete its whole branch via
    // data update before the microtask drain runs.
    host.querySelector('[data-toggle="tmp"]').click();
    data.children = data.children.filter((n) => n.id !== 'scratch');
    dir.update(data);
    await dir.flush();
    check(!host.querySelector('[data-node="scratch"]') && !host.querySelector('[data-node="tmp"]'),
      'branch with pending child refresh is deleted cleanly');
    check(!!host.querySelector('[data-node="docs"]') && !!host.querySelector('[data-node="root"]'),
      'surviving branches remain');
    await dir.flush();
    check(!host.querySelector('[data-node="scratch"]') && !host.querySelector('[data-node="tmp"]'),
      'pending refresh cannot resurrect the deleted branch');
    dir.unmount();
    check(host.childNodes.length === 0, 'cleanup after branch deletion scenario');
  }

  cleanup();
}
