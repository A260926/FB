'use strict';

/*
 * Portal synthetic-event bubbling.
 *
 * Each exported case receives a Node assert-compatible object and drives the real framework
 * (render, createPortal, Component, linkEvent) against the Domino document provided by
 * support/environment.cjs. Events are delivered through dispatchEvent(makeEvent(...)), so the
 * browser's own propagation is never re-dispatched or altered; only Inferno's delegated walk is
 * expected to follow the source component tree across portals.
 */

const { document: doc, makeEvent } = require('../support/environment.cjs');
const {
  render,
  createPortal,
  Component,
  linkEvent,
  newVNode,
  newComponentVNode,
} = require('../.task-build/inferno/index.js');
const { VNodeFlags } = require('../.task-build/inferno-vnode-flags/index.js');

const el = (tag, children, props = null, key = null) =>
  newVNode(VNodeFlags.HtmlElement, tag, null, children, props, key);
const component = (Type, props = null) => newComponentVNode(0, Type, props);
const fragment = (children) =>
  newVNode(VNodeFlags.Fragment, VNodeFlags.Fragment, null, children);

const fire = (node, type = 'click') =>
  node.dispatchEvent(makeEvent(type, { bubbles: true, cancelable: true }));
const microtask = () => new Promise((resolve) => Promise.resolve().then(resolve));

function mountPoint() {
  const node = doc.createElement('div');
  doc.body.appendChild(node);
  return node;
}

function removeAll(...nodes) {
  for (const node of nodes) {
    if (node) {
      node.remove();
    }
  }
}

// Logical propagation order, including nested portals and fragment roots.
async function ancestry(assert) {
  // 1. A portal button bubbles through its ordinary portal ancestors, then jumps back to the
  //    source tree. The physical target container never joins the synthetic chain.
  {
    const root = mountPoint();
    const target = doc.createElement('aside');
    doc.body.appendChild(target);
    const log = [];
    const currentTargets = [];

    render(
      el(
        'section',
        createPortal(
          el(
            'p',
            el('button', 'open', {
              onClick: linkEvent('payload', (data, event) => {
                log.push('button:' + data);
                currentTargets.push(event.currentTarget.tagName);
              }),
            }),
            {
              onClick: (event) => {
                log.push('portal-p');
                currentTargets.push(event.currentTarget.tagName);
              },
            },
          ),
          target,
        ),
        {
          onClick: (event) => {
            log.push('source-section');
            currentTargets.push(event.currentTarget.tagName);
          },
        },
      ),
      root,
    );

    // The shell that owns the physical container listens natively; it still receives the
    // untouched browser event, while Inferno walks the source tree.
    const nativeLog = [];
    target.addEventListener('click', () => nativeLog.push('native-target'));

    fire(target.querySelector('button'));

    assert.deepStrictEqual(log, ['button:payload', 'portal-p', 'source-section']);
    assert.deepStrictEqual(currentTargets, ['BUTTON', 'P', 'SECTION']);
    assert.deepStrictEqual(nativeLog, ['native-target']);
    // The physical container (aside) never appears in the synthetic chain
    assert.ok(!log.includes('aside'));

    render(null, root);
    removeAll(root, target);
  }

  // 2. The chain crosses a nested portal: inner target -> inner placeholder -> enclosing portal
  //    element -> outer placeholder -> source root.
  {
    const root = mountPoint();
    const outerTarget = doc.createElement('div');
    const innerTarget = doc.createElement('div');
    doc.body.appendChild(outerTarget);
    doc.body.appendChild(innerTarget);
    const log = [];

    render(
      el(
        'section',
        createPortal(
          el(
            'div',
            [
              el('b', 'label'),
              createPortal(
                el('button', 'nested', { onClick: () => log.push('inner-button') }),
                innerTarget,
              ),
            ],
            { onClick: () => log.push('outer-portal-div') },
          ),
          outerTarget,
        ),
        { onClick: () => log.push('source-section') },
      ),
      root,
    );

    fire(innerTarget.querySelector('button'));
    assert.deepStrictEqual(log, ['inner-button', 'outer-portal-div', 'source-section']);

    render(null, root);
    removeAll(root, outerTarget, innerTarget);
  }

  // 3. A fragment renders several top-level nodes into the portal target; each one returns to
  //    the same source parent on its own.
  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    render(
      el(
        'section',
        createPortal(
          fragment([
            el('button', 'first', { onClick: () => log.push('first') }, 'a'),
            el('span', 'second', { onClick: () => log.push('second') }, 'b'),
          ]),
          target,
        ),
        { onClick: () => log.push('source-section') },
      ),
      root,
    );

    fire(target.querySelector('button'));
    assert.deepStrictEqual(log, ['first', 'source-section']);
    log.length = 0;
    fire(target.querySelector('span'));
    assert.deepStrictEqual(log, ['second', 'source-section']);

    render(null, root);
    removeAll(root, target);
  }

  // 4. stopPropagation halts the remaining logical ancestors; preventDefault still reaches the
  //    original native event; disabled clicks are filtered along the logical chain.
  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    render(
      el(
        'section',
        createPortal(
          el(
            'p',
            el('button', 'stop', {
              onClick: (event) => {
                log.push('button');
                event.stopPropagation();
              },
            }),
            { onClick: () => log.push('p') },
          ),
          target,
        ),
        { onClick: () => log.push('section') },
      ),
      root,
    );
    fire(target.querySelector('button'));
    assert.deepStrictEqual(log, ['button']);
    render(null, root);
    removeAll(root, target);
  }

  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    let prevented = false;

    render(
      createPortal(
        el('button', 'pd', {
          onClick: (event) => {
            event.preventDefault();
            prevented = event.defaultPrevented;
          },
        }),
        target,
      ),
      root,
    );
    fire(target.querySelector('button'));
    assert.strictEqual(prevented, true);
    render(null, root);
    removeAll(root, target);
  }

  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    render(
      el(
        'section',
        createPortal(
          el('button', 'disabled', { disabled: true, onClick: () => log.push('button') }),
          target,
        ),
        { onClick: () => log.push('section') },
      ),
      root,
    );
    fire(target.querySelector('button'));
    assert.deepStrictEqual(log, []);
    render(null, root);
    removeAll(root, target);
  }

  // 5. Every delegated event type uses the same rule, not only click.
  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    render(
      el(
        'section',
        createPortal(
          el('button', 'md', { onMouseDown: () => log.push('md-button') }),
          target,
        ),
        { onMouseDown: () => log.push('md-section') },
      ),
      root,
    );
    fire(target.querySelector('button'), 'mousedown');
    assert.deepStrictEqual(log, ['md-button', 'md-section']);

    render(null, root);
    removeAll(root, target);
  }
}

// Ownership must follow the current render tree through diffs, updates and re-homing.
async function updates(assert) {
  // 1. A class component swaps its own top-level button for a div via setState; the new node is
  //    still owned by the source page and bubbles back to it.
  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    class Swapper extends Component {
      constructor(props) {
        super(props);
        this.state = { asDiv: false };
      }

      render() {
        return this.state.asDiv
          ? el('div', 'replacement', { onClick: () => log.push('div') })
          : el('button', 'original', {
              onClick: () => {
                log.push('button');
                this.setState({ asDiv: true });
              },
            });
      }
    }

    render(
      el(
        'section',
        createPortal(component(Swapper), target),
        { onClick: () => log.push('source-section') },
      ),
      root,
    );

    fire(target.querySelector('button'));
    assert.deepStrictEqual(log, ['button', 'source-section']);
    await microtask();
    assert.ok(target.querySelector('div') && !target.querySelector('button'));

    log.length = 0;
    fire(target.querySelector('div'));
    assert.deepStrictEqual(log, ['div', 'source-section']);

    render(null, root);
    removeAll(root, target);
  }

  // 2. A function component that returns a fragment keeps every fragment root attributed.
  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    const Fragmented = () =>
      fragment([
        el('button', 'a', { onClick: () => log.push('fn-a') }, 'a'),
        el('button', 'b', { onClick: () => log.push('fn-b') }, 'b'),
      ]);

    render(
      el(
        'section',
        createPortal(component(Fragmented), target),
        { onClick: () => log.push('source-section') },
      ),
      root,
    );

    const buttons = target.querySelectorAll('button');
    fire(buttons[0]);
    assert.deepStrictEqual(log, ['fn-a', 'source-section']);
    log.length = 0;
    fire(buttons[1]);
    assert.deepStrictEqual(log, ['fn-b', 'source-section']);

    render(null, root);
    removeAll(root, target);
  }

  // 3. Ordinary in-place diffing (same element, changed props) retains ownership and updates the
  //    handler through the normal delegated-event bookkeeping.
  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];
    const tree = (label) =>
      el(
        'section',
        createPortal(
          el('button', label, { onClick: () => log.push(label) }),
          target,
        ),
        { onClick: () => log.push('source-section') },
      );

    render(tree('first'), root);
    render(tree('second'), root);
    assert.strictEqual(target.textContent, 'second');
    fire(target.querySelector('button'));
    assert.deepStrictEqual(log, ['second', 'source-section']);

    render(null, root);
    removeAll(root, target);
  }

  // 4. Changing the portal target container re-homes the content without losing its source owner.
  {
    const root = mountPoint();
    const first = doc.createElement('div');
    const second = doc.createElement('div');
    doc.body.appendChild(first);
    doc.body.appendChild(second);
    const log = [];
    const tree = (container) =>
      el(
        'section',
        createPortal(
          el('button', 'move', { onClick: () => log.push('button') }),
          container,
        ),
        { onClick: () => log.push('source-section') },
      );

    render(tree(first), root);
    render(tree(second), root);
    assert.strictEqual(first.childNodes.length, 0);
    assert.ok(second.querySelector('button'));
    fire(second.querySelector('button'));
    assert.deepStrictEqual(log, ['button', 'source-section']);

    render(null, root);
    removeAll(root, first, second);
  }

  // 5. A single portal root replaced by several fragment roots attributes all new roots.
  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];
    const section = (portalChild) =>
      el('section', createPortal(portalChild, target), {
        onClick: () => log.push('source-section'),
      });

    render(section(el('button', 'one', { onClick: () => log.push('one') })), root);
    render(
      section(
        fragment([
          el('button', 'a', { onClick: () => log.push('a') }, 'a'),
          el('button', 'b', { onClick: () => log.push('b') }, 'b'),
        ]),
      ),
      root,
    );

    const buttons = target.querySelectorAll('button');
    assert.strictEqual(buttons.length, 2);
    fire(buttons[0]);
    assert.deepStrictEqual(log, ['a', 'source-section']);
    log.length = 0;
    fire(buttons[1]);
    assert.deepStrictEqual(log, ['b', 'source-section']);

    render(null, root);
    removeAll(root, target);
  }

  // 6. A render() happening synchronously inside a handler cannot retarget the running dispatch
  //    to another source root.
  {
    const firstRoot = mountPoint();
    const secondRoot = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    render(
      el(
        'section',
        createPortal(
          el('button', 'go', {
            onClick: () => {
              log.push('first-button');
              render(el('div', 'fresh'), secondRoot);
            },
          }),
          target,
        ),
        { onClick: () => log.push('first-section') },
      ),
      firstRoot,
    );

    fire(target.querySelector('button'));
    assert.deepStrictEqual(log, ['first-button', 'first-section']);

    render(null, firstRoot);
    render(null, secondRoot);
    removeAll(firstRoot, secondRoot, target);
  }
}

// Shared target containers and teardown isolation.
async function isolation(assert) {
  // 1. Two independent render roots portal into the same physical container. A click in each
  //    returns only to its own page; the other application's handlers never run.
  {
    const rootA = mountPoint();
    const rootB = mountPoint();
    const shared = doc.createElement('section');
    doc.body.appendChild(shared);
    const log = [];

    render(
      el(
        'div',
        createPortal(
          el('button', 'a', { onClick: () => log.push('A-button') }),
          shared,
        ),
        { onClick: () => log.push('A-page') },
      ),
      rootA,
    );
    render(
      el(
        'div',
        createPortal(
          el('button', 'b', { onClick: () => log.push('B-button') }),
          shared,
        ),
        { onClick: () => log.push('B-page') },
      ),
      rootB,
    );

    const buttons = shared.querySelectorAll('button');
    fire(buttons[0]);
    assert.deepStrictEqual(log, ['A-button', 'A-page']);
    log.length = 0;
    fire(buttons[1]);
    assert.deepStrictEqual(log, ['B-button', 'B-page']);

    render(null, rootA);
    render(null, rootB);
    removeAll(rootA, rootB, shared);
  }

  // 2. A normal node owned by the container's own application keeps ordinary physical
  //    delegation, while the portal content beside it jumps back to its own source page.
  {
    const shellRoot = mountPoint();
    const pageRoot = mountPoint();
    const log = [];

    // The shell renders the overlay host and its own ordinary button inside it.
    render(
      el('div', [
        el(
          'div',
          el('button', 'shell-action', { onClick: () => log.push('shell-button') }),
          { onClick: () => log.push('shell-host') },
        ),
      ]),
      shellRoot,
    );
    // shellRoot > outer div > host div; the page portals into this shell-owned host
    const host = shellRoot.firstChild.firstChild;

    // The page portals into the shell-owned host.
    render(
      el(
        'section',
        createPortal(
          el('button', 'page-action', { onClick: () => log.push('page-button') }),
          host,
        ),
        { onClick: () => log.push('page-section') },
      ),
      pageRoot,
    );

    const shellButton = host.querySelector('button');
    const pageButton = host.querySelectorAll('button')[1];

    fire(pageButton);
    assert.deepStrictEqual(log, ['page-button', 'page-section']);
    log.length = 0;
    fire(shellButton);
    assert.deepStrictEqual(log, ['shell-button', 'shell-host']);

    render(null, pageRoot);
    render(null, shellRoot);
    removeAll(shellRoot, pageRoot);
  }

  // 3. After a portal unmounts, an old node re-inserted by foreign code cannot invoke the page's
  //    handlers through stale ownership.
  {
    const root = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    render(
      el(
        'section',
        createPortal(
          el('button', 'x', { onClick: () => log.push('button') }),
          target,
        ),
        { onClick: () => log.push('section') },
      ),
      root,
    );

    const detached = target.querySelector('button');
    render(null, root);
    assert.strictEqual(target.childNodes.length, 0);

    target.appendChild(detached);
    fire(detached);
    assert.deepStrictEqual(log, []);

    removeAll(root, target);
  }

  // 4. Unmounting one whole source root leaves other roots and ordinary document delegation
  //    working in the same document.
  {
    const rootA = mountPoint();
    const rootB = mountPoint();
    const target = doc.createElement('div');
    doc.body.appendChild(target);
    const log = [];

    render(
      el(
        'div',
        createPortal(
          el('button', 'a', { onClick: () => log.push('A') }),
          target,
        ),
      ),
      rootA,
    );
    render(
      el('div', el('button', 'b', { onClick: () => log.push('B') })),
      rootB,
    );

    render(null, rootA);
    fire(rootB.querySelector('button'));
    assert.deepStrictEqual(log, ['B']);

    // A brand-new ordinary tree still delegates normally after the teardown.
    log.length = 0;
    render(
      el('div', el('button', 'c', { onClick: () => log.push('C') })),
      rootB,
    );
    fire(rootB.querySelector('button'));
    assert.deepStrictEqual(log, ['C']);

    render(null, rootB);
    removeAll(rootA, rootB, target);
  }
}

module.exports = { ancestry, updates, isolation };
