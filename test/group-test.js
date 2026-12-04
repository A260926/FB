/* eslint-disable import/no-extraneous-dependencies, no-await-in-loop, react/prop-types, react/destructuring-assignment, react/prefer-stateless-function, react/require-default-props, no-underscore-dangle, no-param-reassign, no-use-before-define, max-len, no-void, no-restricted-properties, class-methods-use-this */
// Tests for CollapseGroup / CollapseGroupItem.
//
// Runs against the Babel-built CommonJS output in ../lib (produced by
// `npm run lib`, which `npm run test:group` runs first) — the same artifact
// task_support/baseline.cjs exercises. The suite renders the REAL
// CollapseGroup + REAL Collapse through react-dom into jsdom and counts REAL
// child component mounts/unmounts. jsdom has no layout engine, so a tiny
// height-transition simulator is installed on the HTMLElement clientHeight
// getter: collapse nodes animate their measured height towards the inline
// target exactly like a CSS height transition, which lets Collapse's own
// checkTimeout polling observe real intermediate heights and the final zero.
// The group handoff therefore advances only from Collapse's genuine
// isFullyClosed onRest notification.

const test = require('tape');
const {JSDOM} = require('jsdom');

const dom = new JSDOM('<!doctype html><html><body></body></html>', {
  url: 'http://localhost/group-test',
  pretendToBeVisual: true
});
const {window} = dom;

global.window = window;
global.self = window;
global.document = window.document;
global.navigator = window.navigator;
global.HTMLElement = window.HTMLElement;
global.Element = window.Element;
global.Node = window.Node;
global.Event = window.Event;
global.MouseEvent = window.MouseEvent;
global.KeyboardEvent = window.KeyboardEvent;
global.MutationObserver = window.MutationObserver;
global.getComputedStyle = window.getComputedStyle.bind(window);
global.requestAnimationFrame = window.requestAnimationFrame.bind(window);
global.cancelAnimationFrame = window.cancelAnimationFrame.bind(window);

const React = require('react');
const ReactDOM = require('react-dom');
const {act} = require('react-dom/test-utils');
const {Collapse} = require('../lib/Collapse');
const {CollapseGroup, CollapseGroupItem} = require('../lib/CollapseGroup');

const GROUP_THEME = {collapse: 'group-collapse', content: 'group-content'};
const INNER_THEME = {collapse: 'inner-collapse', content: 'inner-content'};
const SIM_DURATION = 220;


// ---------------------------------------------------------------------------
// Height/layout simulation (drives the real Collapse measurement loop)
// ---------------------------------------------------------------------------

const tweens = new WeakMap();

const parsePx = value => {
  if (typeof value !== 'string') {
    return null;
  }
  const n = parseFloat(value);
  return Number.isFinite(n) ? n : null;
};

const contentNaturalHeight = contentEl => {
  const markers = contentEl.querySelectorAll ? contentEl.querySelectorAll('[data-sim-height]') : [];
  let max = 0;
  markers.forEach(marker => {
    const h = parseInt(marker.getAttribute('data-sim-height'), 10);
    if (Number.isFinite(h)) {
      max = Math.max(max, h);
    }
  });
  return max || 200;
};

const collapseTargetHeight = el => {
  const height = el.style && el.style.height;
  if (height === 'auto' || height === '') {
    const content = el.querySelector('.group-content, .inner-content, .ReactCollapse--content');
    return content ? contentNaturalHeight(content) : 0;
  }
  const px = parsePx(height);
  return px === null ? 0 : px;
};

const easeInOutQuad = p => (p < 0.5 ? 2 * p * p : 1 - Math.pow(-2 * p + 2, 2) / 2);

const simulateHeight = el => {
  const now = Date.now();
  const target = collapseTargetHeight(el);
  let tween = tweens.get(el);

  if (!tween) {
    tween = {from: target, to: target, start: now, duration: SIM_DURATION};
    tweens.set(el, tween);
    return target;
  }

  if (target !== tween.to) {
    const progress = Math.min(1, Math.max(0, (now - tween.start) / tween.duration));
    const current = tween.from + (tween.to - tween.from) * easeInOutQuad(progress);
    tween.from = current;
    tween.to = target;
    tween.start = now;
    tween.duration = el.__simDuration || SIM_DURATION;
  }

  const progress = Math.min(1, Math.max(0, (now - tween.start) / tween.duration));
  return tween.from + (tween.to - tween.from) * easeInOutQuad(progress);
};

const setSimDuration = (el, ms) => {
  el.__simDuration = ms;
};

const findClientHeightDescriptor = () => {
  let proto = window.HTMLElement.prototype;
  while (proto && proto !== Object.prototype) {
    const descriptor = Object.getOwnPropertyDescriptor(proto, 'clientHeight');
    if (descriptor) {
      return {proto, descriptor};
    }
    proto = Object.getPrototypeOf(proto);
  }
  return {proto: window.HTMLElement.prototype, descriptor: undefined};
};

const {proto: clientHeightProto, descriptor: clientHeightDescriptor} = findClientHeightDescriptor();
Object.defineProperty(clientHeightProto, 'clientHeight', {
  configurable: true,
  get() {
    const el = this;
    const className = typeof el.className === 'string' ? el.className : '';
    if (
      className.indexOf('group-collapse') !== -1
      || className.indexOf('inner-collapse') !== -1
      || className.indexOf('ReactCollapse--collapse') !== -1
    ) {
      return simulateHeight(el);
    }
    if (
      className.indexOf('group-content') !== -1
      || className.indexOf('inner-content') !== -1
      || className.indexOf('ReactCollapse--content') !== -1
    ) {
      return contentNaturalHeight(el);
    }
    if (clientHeightDescriptor && clientHeightDescriptor.get) {
      return clientHeightDescriptor.get.call(el);
    }
    return 0;
  }
});


// ---------------------------------------------------------------------------
// Test utilities
// ---------------------------------------------------------------------------

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

async function waitFor(predicate, options = {}) {
  const {timeout = 3000, interval = 8, label = 'condition'} = options;
  const started = Date.now();
  let lastError;
  while (Date.now() - started < timeout) {
    try {
      const value = predicate();
      if (value) {
        return value;
      }
    } catch (err) {
      lastError = err;
    }
    await sleep(interval);
  }
  throw new Error(`waitFor timed out waiting for ${label}${lastError ? `: ${lastError.message}` : ''}`);
}

function asyncTest(name, fn) {
  test(name, t => {
    Promise.resolve()
      .then(() => fn(t))
      .then(() => t.end())
      .catch(err => {
        t.fail(err && err.stack ? err.stack : String(err));
        t.end();
      })
      .then(() => {
        // Always tear the rendered tree down so a failed assertion cannot
        // leave Collapse polling timers alive between scenarios.
        unmountDom();
      });
  });
}

function createMountCounts() {
  return {mount: {}, unmount: {}, timeline: []};
}

function trackMounts(counts, id) {
  counts.mount[id] = (counts.mount[id] || 0) + 1;
  counts.timeline.push({type: 'mount', id, at: Date.now()});
}

function trackUnmounts(counts, id) {
  counts.unmount[id] = (counts.unmount[id] || 0) + 1;
  counts.timeline.push({type: 'unmount', id, at: Date.now()});
}

class HeavyPanel extends React.Component {
  componentDidMount() {
    if (this.props.onMount) {
      this.props.onMount(this.props.id);
    }
  }

  componentWillUnmount() {
    if (this.props.onUnmount) {
      this.props.onUnmount(this.props.id);
    }
  }

  render() {
    const {id, height = 200, children, label} = this.props;
    return React.createElement(
      'div',
      {
        className: 'heavy-panel',
        'data-panel': id,
        'data-sim-height': String(height),
        style: {padding: 14, border: '1px solid #999', borderRadius: 8, background: 'rgba(0,0,0,0.04)'}
      },
      React.createElement('h3', {style: {margin: '0 0 8px'}}, label || `Heavy panel ${id}`),
      children,
      React.createElement(
        'div',
        {className: 'filler', 'data-filler': id},
        `Subtree ${id}: heavy settings content. Mount counters prove real child instances are created and destroyed; the group never keeps two such subtrees alive at once.`
      )
    );
  }
}

class PreservedInput extends React.Component {
  constructor(props) {
    super(props);
    this.state = {value: ''};
  }

  onChange = event => {
    this.setState({value: event.target.value});
  };

  render() {
    return React.createElement('input', {
      className: 'preserve-input',
      type: 'text',
      'data-testid': 'preserve-input',
      placeholder: 'type something to prove state survives',
      value: this.state.value,
      onChange: this.onChange
    });
  }
}

function setNativeInputValue(input, value) {
  const descriptor = Object.getOwnPropertyDescriptor(window.HTMLInputElement.prototype, 'value');
  descriptor.set.call(input, value);
  input.dispatchEvent(new window.Event('input', {bubbles: true}));
}

let activeContainer = null;

function mountIntoDom(element) {
  const container = document.createElement('div');
  container.setAttribute('data-test-root', 'group-test');
  document.body.appendChild(container);
  activeContainer = container;
  ReactDOM.render(element, container);
  return container;
}

function unmountDom() {
  if (activeContainer) {
    ReactDOM.unmountComponentAtNode(activeContainer);
    activeContainer.remove();
    activeContainer = null;
  }
  document.body.innerHTML = '';
}

const outerCollapseEl = root => root.querySelector('.group-collapse');
const panelEl = (root, key) => root.querySelector(`[data-panel="${key}"]`);
const currentOuterHeight = root => {
  const el = outerCollapseEl(root);
  return el ? simulateHeight(el) : null;
};

function clickElement(node) {
  act(() => {
    node.dispatchEvent(new window.MouseEvent('click', {bubbles: true, cancelable: true}));
  });
}

// Stateful harness mirroring a page that owns activeKey and the item list.
class GroupHarness extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      activeKey: props.activeKey === undefined ? 'A' : props.activeKey,
      order: props.order || ['A', 'B', 'C'],
      items: props.items || ['A', 'B', 'C']
    };
    this.groupRef = React.createRef();
    this.api = {
      setActive: key => this.setState({activeKey: key}),
      setOrder: order => this.setState({order}),
      setItems: items => this.setState({items}),
      getState: () => this.state,
      groupInstance: () => this.groupRef.current
    };
  }

  render() {
    const {activeKey, order, items} = this.state;
    const {counts, groupOnWork, groupOnRest, itemCallbacks, heights, extraFor} = this.props;
    const visibleKeys = order.filter(key => items.indexOf(key) !== -1);

    return React.createElement(
      'div',
      {className: 'harness'},
      React.createElement(
        'div',
        {className: 'controls'},
        ['A', 'B', 'C', null].map(key => React.createElement(
          'button',
          {
            key: key === null ? 'null' : key,
            type: 'button',
            'data-action': key === null ? 'active-null' : `active-${key}`,
            onClick: () => this.setState({activeKey: key})
          },
          key === null ? 'None' : `Select ${key}`
        ))
      ),
      React.createElement(
        CollapseGroup,
        {
          ref: this.groupRef,
          activeKey,
          theme: GROUP_THEME,
          checkTimeout: 12,
          onWork: groupOnWork,
          onRest: groupOnRest
        },
        visibleKeys.map(key => {
          const callbacks = itemCallbacks && itemCallbacks[key] ? itemCallbacks[key] : {};
          return React.createElement(
            CollapseGroupItem,
            {
              key: `item-${key}`,
              itemKey: key,
              onWork: callbacks.onWork,
              onRest: callbacks.onRest
            },
            React.createElement(
              HeavyPanel,
              {
                id: key,
                height: (heights && heights[key]) || 200,
                onMount: id => trackMounts(counts, id),
                onUnmount: id => trackUnmounts(counts, id)
              },
              extraFor ? extraFor(key) : null
            )
          );
        })
      )
    );
  }
}

function renderHarnessWithApi(props = {}) {
  const counts = props.counts || createMountCounts();
  const apiHolder = {};
  const HarnessWithApi = class extends GroupHarness {
    constructor(p) {
      super(p);
      apiHolder.api = this.api;
    }
  };
  const container = mountIntoDom(React.createElement(HarnessWithApi, {...props, counts}));
  return {container, counts, api: apiHolder.api};
}


// ---------------------------------------------------------------------------
// Scenario 1: initial mount
// ---------------------------------------------------------------------------

asyncTest('initial active item is shown directly; other items are not mounted', async t => {
  const {container, counts} = renderHarnessWithApi({activeKey: 'A'});

  const collapse = outerCollapseEl(container);
  t.ok(collapse, 'outer Collapse rendered');
  t.equal(collapse.style.height, 'auto', 'initial active panel renders at height auto (no from-0 animation)');
  t.ok(panelEl(container, 'A'), 'A content is mounted');
  t.notOk(panelEl(container, 'B'), 'B content is not mounted initially');
  t.notOk(panelEl(container, 'C'), 'C content is not mounted initially');
  t.equal(counts.mount.A, 1, 'A real child mounted exactly once');
  t.equal(counts.mount.B, undefined, 'B real child never mounted');
  t.equal(counts.mount.C, undefined, 'C real child never mounted');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 2: fast A -> B -> C with mount counts
// ---------------------------------------------------------------------------

asyncTest('fast A->B->C: B never mounts; handoff waits for real zero; one subtree at a time', async t => {
  const groupRest = [];
  const {container, counts, api} = renderHarnessWithApi({
    activeKey: 'A',
    groupOnRest: payload => groupRest.push(payload)
  });

  await sleep(30);
  t.ok(outerCollapseEl(container), 'A collapse present');

  act(() => api.setActive('B'));

  const midHeight = await waitFor(
    () => {
      const h = currentOuterHeight(container);
      return h !== null && h > 40 && h < 170 ? h : null;
    },
    {label: 'A mid-close height'}
  );
  t.ok(midHeight > 40 && midHeight < 170, `A is mid-close at simulated height ${midHeight.toFixed(1)}`);

  // Core gate: while A's measured height is still non-zero, new content is absent.
  t.ok(panelEl(container, 'A'), 'A content still mounted while closing');
  t.notOk(panelEl(container, 'B'), 'B content not mounted while A height is still non-zero');
  t.notOk(panelEl(container, 'C'), 'C content not mounted while A height is still non-zero');
  t.equal(counts.mount.B, undefined, 'B child has no mount count during A close');
  t.equal(counts.unmount.A, undefined, 'A not unmounted before reaching closed state');

  // Redirect B -> C while A is still closing.
  act(() => api.setActive('C'));
  await sleep(40);
  t.notOk(panelEl(container, 'B'), 'B still absent after redirect to C');
  t.equal(counts.mount.B, undefined, 'B never mounted in the whole rapid sequence');

  await waitFor(
    () => panelEl(container, 'C') && outerCollapseEl(container).style.height === 'auto',
    {timeout: 4000, label: 'C mounted and expanded'}
  );

  t.ok(panelEl(container, 'C'), 'C content mounted after A fully closed');
  t.notOk(panelEl(container, 'A'), 'A content unmounted after handoff');
  t.notOk(panelEl(container, 'B'), 'B content never appeared');
  t.equal(counts.mount.A, 1, 'A mounted once');
  t.equal(counts.unmount.A, 1, 'A unmounted exactly once after real close');
  t.equal(counts.mount.B, undefined, 'B mount count stays zero');
  t.equal(counts.mount.C, 1, 'C mounted once');
  t.equal(counts.unmount.C, undefined, 'C still mounted at end');

  const settledEvents = groupRest
    .map((p, i) => ({
      i,
      closed: p.isFullyClosed === true && p.isOpened === false,
      opened: p.isFullyOpened === true && p.isOpened === true
    }))
    .filter(e => e.closed || e.opened);
  const aClosed = settledEvents.find(e => e.closed);
  const cOpened = settledEvents.find(e => e.opened);
  t.ok(aClosed, 'group received A real closed rest notification');
  t.ok(cOpened, 'group received C real opened rest notification');
  if (aClosed && cOpened) {
    t.ok(aClosed.i < cOpened.i, 'A closed notification is delivered before C opened notification');
  }

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 3: close interrupted by re-selecting A
// ---------------------------------------------------------------------------

asyncTest('close interrupted by re-selecting A reverses from current height and keeps A instances/input', async t => {
  const {container, counts, api} = renderHarnessWithApi({
    activeKey: 'A',
    extraFor: key => (key === 'A' ? React.createElement(PreservedInput) : null)
  });

  await sleep(30);
  const input = container.querySelector('.preserve-input');
  t.ok(input, 'A input rendered');
  setNativeInputValue(input, 'keep-me');
  await sleep(20);
  t.equal(input.value, 'keep-me', 'input state accepted');

  const panelNodeBefore = panelEl(container, 'A');
  const collapseNodeBefore = outerCollapseEl(container);

  act(() => api.setActive('B'));
  const midHeight = await waitFor(
    () => {
      const h = currentOuterHeight(container);
      return h !== null && h > 40 && h < 170 ? h : null;
    },
    {label: 'A mid-close for reopen'}
  );
  t.ok(midHeight > 40, 'A is visibly closing before reopen');

  act(() => api.setActive('A'));

  await waitFor(
    () => outerCollapseEl(container) && outerCollapseEl(container).style.height === 'auto',
    {timeout: 4000, label: 'A reversed back to fully open'}
  );

  const inputAfter = container.querySelector('.preserve-input');
  t.ok(inputAfter, 'A input still in DOM');
  t.equal(inputAfter, input, 'same input DOM node preserved (subtree never remounted)');
  t.equal(inputAfter.value, 'keep-me', 'input value/state preserved across close-and-reopen');
  t.equal(panelEl(container, 'A'), panelNodeBefore, 'same A panel root node');
  t.equal(outerCollapseEl(container), collapseNodeBefore, 'same outer Collapse node');
  t.equal(counts.mount.A, 1, 'A component instance mounted exactly once');
  t.equal(counts.unmount.A, undefined, 'A was never unmounted');
  t.equal(counts.mount.B, undefined, 'B never mounted during the interrupted switch');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 4: expanding B replaced by C
// ---------------------------------------------------------------------------

asyncTest('expanding B replaced by C closes B first, then enters C from zero', async t => {
  const {container, counts, api} = renderHarnessWithApi({activeKey: 'A'});
  await sleep(30);

  act(() => api.setActive('B'));
  await waitFor(() => panelEl(container, 'B'), {label: 'B mounted'});
  const bExpanding = await waitFor(
    () => {
      const h = currentOuterHeight(container);
      return h !== null && h > 20 && h < 190 ? h : null;
    },
    {label: 'B mid-expand'}
  );
  t.ok(bExpanding > 20 && bExpanding < 190, `B is expanding (h=${bExpanding.toFixed(1)})`);
  t.equal(counts.mount.B, 1, 'B mounted and started expanding');

  act(() => api.setActive('C'));

  await waitFor(
    () => panelEl(container, 'C') && outerCollapseEl(container).style.height === 'auto',
    {timeout: 4000, label: 'C after B close'}
  );

  t.notOk(panelEl(container, 'B'), 'B unmounted after closing');
  t.ok(panelEl(container, 'C'), 'C mounted');
  t.equal(counts.mount.B, 1, 'B mounted once');
  t.equal(counts.unmount.B, 1, 'B unmounted once after its close completed');
  t.equal(counts.mount.C, 1, 'C mounted once');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 5: reorder identity
// ---------------------------------------------------------------------------

asyncTest('reordering items keeps current content identity (no remount)', async t => {
  const {container, counts, api} = renderHarnessWithApi({activeKey: 'A'});
  await sleep(30);

  const collapseBefore = outerCollapseEl(container);
  const panelABefore = panelEl(container, 'A');
  t.ok(collapseBefore && panelABefore, 'A shown before reorder');

  act(() => api.setOrder(['C', 'A', 'B']));
  await sleep(60);

  t.equal(outerCollapseEl(container), collapseBefore, 'outer Collapse node identity preserved across reorder');
  t.equal(panelEl(container, 'A'), panelABefore, 'A content DOM node identity preserved across reorder');
  t.ok(panelEl(container, 'A'), 'A still the active panel after reorder');
  t.equal(counts.mount.A, 1, 'A real component not remounted by reorder');
  t.equal(counts.unmount.A, undefined, 'A not unmounted by reorder');

  act(() => api.setOrder(['B', 'C', 'A']));
  await sleep(60);
  t.equal(panelEl(container, 'A'), panelABefore, 'A identity still preserved after second reorder');
  t.equal(counts.mount.A, 1, 'A mount count still one');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 6: delete current + re-add same key (new generation, stale guard)
// ---------------------------------------------------------------------------

asyncTest('deleting the current item unmounts it; re-adding same key is a new instance; stale rest is ignored', async t => {
  const {container, counts, api} = renderHarnessWithApi({activeKey: 'A'});
  await sleep(30);
  const oldPanelNode = panelEl(container, 'A');
  t.equal(counts.mount.A, 1, 'A initially mounted');

  act(() => api.setItems(['B', 'C']));
  await waitFor(() => !outerCollapseEl(container), {label: 'group empty after A deleted'});
  t.notOk(panelEl(container, 'A'), 'deleted A content removed');
  t.equal(counts.unmount.A, 1, 'old A instance unmounted on deletion');
  t.equal(counts.mount.A, 1, 'no second A yet');

  act(() => api.setItems(['A', 'B', 'C']));
  await waitFor(
    () => panelEl(container, 'A') && outerCollapseEl(container).style.height === 'auto',
    {timeout: 4000, label: 're-added A settled'}
  );
  const newPanelNode = panelEl(container, 'A');
  t.ok(newPanelNode, 're-added A mounted');
  t.notEqual(newPanelNode, oldPanelNode, 're-added A is a new DOM instance');
  t.equal(counts.mount.A, 2, 'same key re-added counts as a new mounted instance');
  t.equal(counts.unmount.A, 1, 'old instance stayed unmounted');

  const groupInstance = api.groupInstance();
  t.ok(groupInstance, 'group instance exposed');
  const currentToken = groupInstance.state.slot.instanceId;
  act(() => {
    groupInstance.handleSlotRest(currentToken + 100000, {
      isFullyOpened: false,
      isFullyClosed: true,
      isOpened: false,
      containerHeight: 0,
      contentHeight: 200
    });
  });
  await sleep(50);
  t.equal(groupInstance.state.slot.instanceId, currentToken, 'stale old-instance rest did not change slot generation');
  t.ok(panelEl(container, 'A'), 'new A remains mounted after stale notification');
  t.equal(counts.mount.A, 2, 'stale notification caused no extra mount');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 7: delete current together with activeKey change
// ---------------------------------------------------------------------------

asyncTest('deleting current item together with new activeKey picks the surviving item', async t => {
  const {container, counts, api} = renderHarnessWithApi({activeKey: 'A'});
  await sleep(30);

  act(() => {
    api.setItems(['B', 'C']);
    api.setActive('B');
  });

  await waitFor(
    () => panelEl(container, 'B') && outerCollapseEl(container).style.height === 'auto',
    {timeout: 4000, label: 'B after A deletion'}
  );
  t.notOk(panelEl(container, 'A'), 'A gone');
  t.ok(panelEl(container, 'B'), 'surviving B selected');
  t.equal(counts.unmount.A, 1, 'A unmounted');
  t.equal(counts.mount.B, 1, 'B mounted');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 8: candidate removed while waiting; null / missing activeKey
// ---------------------------------------------------------------------------

asyncTest('candidate removed while waiting never enters; null/missing activeKey keeps empty after close', async t => {
  const groupRest = [];
  const {container, counts, api} = renderHarnessWithApi({
    activeKey: 'A',
    groupOnRest: p => groupRest.push(p)
  });
  await sleep(30);

  act(() => api.setActive('B'));
  await waitFor(() => currentOuterHeight(container) !== null && currentOuterHeight(container) < 180, {label: 'A closing'});
  act(() => api.setItems(['A', 'C']));
  await sleep(100);
  t.equal(counts.mount.B, undefined, 'removed candidate B never mounted');

  await waitFor(() => !outerCollapseEl(container), {timeout: 4000, label: 'empty after missing target'});
  t.notOk(panelEl(container, 'A'), 'A unmounted');
  t.notOk(panelEl(container, 'B'), 'B absent');
  t.notOk(panelEl(container, 'C'), 'C not auto-selected');
  t.equal(counts.unmount.A, 1, 'A closed and unmounted');

  // Restore the item list and select A in one update, exactly like a page
  // that owns both pieces of state: the stale intermediate activeKey='B'
  // never commits a panel.
  act(() => {
    api.setItems(['A', 'B', 'C']);
    api.setActive('A');
  });
  await waitFor(
    () => panelEl(container, 'A') && outerCollapseEl(container).style.height === 'auto',
    {timeout: 4000, label: 'A back'}
  );
  act(() => api.setActive(null));
  await waitFor(() => !outerCollapseEl(container), {timeout: 4000, label: 'empty after null'});
  t.equal(counts.unmount.A, 2, 'A instance from re-selection also unmounted after null close');

  act(() => api.setActive('does-not-exist'));
  await sleep(200);
  t.notOk(outerCollapseEl(container), 'unknown activeKey renders nothing');

  t.ok(groupRest.some(p => p.isFullyClosed === true && p.isOpened === false), 'real closed rests observed');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 9: user callbacks keep receiving real per-panel notifications
// ---------------------------------------------------------------------------

asyncTest('user onWork/onRest callbacks receive the real per-panel notifications and are not overridden', async t => {
  const groupWork = [];
  const groupRest = [];
  const itemCallbacks = {
    A: {onWork: p => itemCallbacks.A.work.push(p), onRest: p => itemCallbacks.A.rest.push(p), work: [], rest: []},
    B: {onWork: p => itemCallbacks.B.work.push(p), onRest: p => itemCallbacks.B.rest.push(p), work: [], rest: []},
    C: {onWork: p => itemCallbacks.C.work.push(p), onRest: p => itemCallbacks.C.rest.push(p), work: [], rest: []}
  };

  const {container, api} = renderHarnessWithApi({
    activeKey: 'A',
    groupOnWork: p => groupWork.push(p),
    groupOnRest: p => groupRest.push(p),
    itemCallbacks
  });
  await sleep(30);

  act(() => api.setActive('B'));
  await waitFor(
    () => panelEl(container, 'B') && outerCollapseEl(container).style.height === 'auto',
    {timeout: 4000, label: 'B settled for callbacks'}
  );

  const aCloseRest = itemCallbacks.A.rest.find(p => p.isFullyClosed === true && p.isOpened === false);
  t.ok(aCloseRest, 'Item A onRest got its own real closed notification');
  t.equal(typeof aCloseRest.containerHeight, 'number', 'payload carries measured containerHeight');
  t.equal(aCloseRest.contentHeight, 200, 'payload carries measured contentHeight');

  const bOpenRest = itemCallbacks.B.rest.find(p => p.isFullyOpened === true && p.isOpened === true);
  t.ok(bOpenRest, 'Item B onRest got its own real opened notification');

  t.ok(groupRest.some(p => p.isFullyClosed === true && p.isOpened === false), 'Group onRest got A close');
  t.ok(groupRest.some(p => p.isFullyOpened === true && p.isOpened === true), 'Group onRest got B open');
  t.ok(groupWork.some(p => p.isOpened === false), 'Group onWork saw closing work');
  t.ok(groupWork.some(p => p.isOpened === true), 'Group onWork saw opening work');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 10: nested standalone Collapse cannot complete the outer handoff
// ---------------------------------------------------------------------------

class NestedCollapseToggle extends React.Component {
  constructor(props) {
    super(props);
    this.state = {opened: false};
  }

  render() {
    const {opened} = this.state;
    const {counts} = this.props;
    return React.createElement(
      'div',
      {className: 'nested-wrap'},
      React.createElement(
        'button',
        {
          type: 'button',
          'data-nested-toggle': true,
          onClick: () => this.setState({opened: !opened})
        },
        'Toggle nested Collapse'
      ),
      React.createElement(
        Collapse,
        {isOpened: opened, theme: {collapse: 'ReactCollapse--collapse', content: 'ReactCollapse--content'}, checkTimeout: 12},
        React.createElement(
          HeavyPanel,
          {
            id: 'nested',
            height: 120,
            onMount: id => trackMounts(counts, id),
            onUnmount: id => trackUnmounts(counts, id)
          }
        )
      )
    );
  }
}

asyncTest('nested plain Collapse toggles do not complete the outer group handoff', async t => {
  const outerRest = [];
  const nestedCounts = createMountCounts();
  const {container, counts, api} = renderHarnessWithApi({
    activeKey: 'A',
    groupOnRest: p => outerRest.push(p),
    extraFor: key => (key === 'A' ? React.createElement(NestedCollapseToggle, {counts: nestedCounts}) : null)
  });
  await sleep(30);

  t.ok(container.querySelector('[data-nested-toggle]'), 'nested collapse toggle present');
  clickElement(container.querySelector('[data-nested-toggle]'));
  await sleep(150);
  t.equal(api.groupInstance().state.slot.itemKey, 'A', 'outer group still owns A after nested toggle');
  t.equal(counts.mount.A, 1, 'A instance unaffected by nested Collapse');

  act(() => api.setActive('B'));
  await waitFor(
    () => panelEl(container, 'B') && outerCollapseEl(container).style.height === 'auto',
    {timeout: 4000, label: 'outer B after nested activity'}
  );
  t.ok(outerRest.some(p => p.isFullyClosed === true && p.isOpened === false), 'outer close rest still fires from the outer Collapse');
  t.ok(panelEl(container, 'B'), 'outer handoff completed normally');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Scenario 11: two-layer groups switching simultaneously
// ---------------------------------------------------------------------------

class InnerGroup extends React.Component {
  render() {
    const {activeKey, counts, outerId} = this.props;
    return React.createElement(
      CollapseGroup,
      {activeKey, theme: INNER_THEME, checkTimeout: 10},
      React.createElement(
        CollapseGroupItem,
        {itemKey: 'X'},
        React.createElement(HeavyPanel, {
          id: `${outerId}-X`,
          height: 130,
          onMount: id => trackMounts(counts, id),
          onUnmount: id => trackUnmounts(counts, id)
        })
      ),
      React.createElement(
        CollapseGroupItem,
        {itemKey: 'Y'},
        React.createElement(HeavyPanel, {
          id: `${outerId}-Y`,
          height: 130,
          onMount: id => trackMounts(counts, id),
          onUnmount: id => trackUnmounts(counts, id)
        })
      )
    );
  }
}

class OuterPanel extends React.Component {
  componentDidMount() {
    if (this.props.onMount) {
      this.props.onMount(this.props.id);
    }
  }

  componentWillUnmount() {
    if (this.props.onUnmount) {
      this.props.onUnmount(this.props.id);
    }
  }

  render() {
    const {id, innerKey, onInnerSwitch, innerCounts} = this.props;
    return React.createElement(
      'div',
      {className: 'outer-panel', 'data-outer': id, 'data-sim-height': '320'},
      React.createElement('h4', null, `Outer ${id} (inner: ${innerKey})`),
      React.createElement(
        'button',
        {
          type: 'button',
          'data-inner-switch': id,
          onClick: () => onInnerSwitch(id)
        },
        `Switch inner group of ${id} X<->Y`
      ),
      React.createElement(InnerGroup, {activeKey: innerKey, counts: innerCounts, outerId: id})
    );
  }
}

class TwoLayerHarness extends React.Component {
  constructor(props) {
    super(props);
    this.state = {outerKey: 'O1', innerKeys: {O1: 'X', O2: 'X'}};
    this.api = {
      setOuter: key => this.setState({outerKey: key}),
      switchInner: outerId => this.setState(prev => ({
        innerKeys: {...prev.innerKeys, [outerId]: prev.innerKeys[outerId] === 'X' ? 'Y' : 'X'}
      }))
    };
  }

  render() {
    const {outerKey, innerKeys} = this.state;
    const {outerCounts, innerCountsO1, innerCountsO2, outerRest} = this.props;
    return React.createElement(
      'div',
      {className: 'two-layer'},
      React.createElement(
        'button',
        {
          type: 'button',
          'data-outer-switch': true,
          onClick: () => this.setState({outerKey: outerKey === 'O1' ? 'O2' : 'O1'})
        },
        'Switch outer group'
      ),
      React.createElement(
        CollapseGroup,
        {activeKey: outerKey, theme: GROUP_THEME, checkTimeout: 12, onRest: p => outerRest.push(p)},
        React.createElement(
          CollapseGroupItem,
          {itemKey: 'O1'},
          React.createElement(OuterPanel, {
            id: 'O1',
            innerKey: innerKeys.O1,
            onInnerSwitch: id => this.api.switchInner(id),
            innerCounts: innerCountsO1,
            onMount: id => trackMounts(outerCounts, id),
            onUnmount: id => trackUnmounts(outerCounts, id)
          })
        ),
        React.createElement(
          CollapseGroupItem,
          {itemKey: 'O2'},
          React.createElement(OuterPanel, {
            id: 'O2',
            innerKey: innerKeys.O2,
            onInnerSwitch: id => this.api.switchInner(id),
            innerCounts: innerCountsO2,
            onMount: id => trackMounts(outerCounts, id),
            onUnmount: id => trackUnmounts(outerCounts, id)
          })
        )
      )
    );
  }
}

asyncTest('two groups switch simultaneously: inner handoff completes but cannot advance the outer', async t => {
  const outerCounts = createMountCounts();
  const innerCountsO1 = createMountCounts();
  const innerCountsO2 = createMountCounts();
  const outerRest = [];
  const apiHolder = {};

  const container = mountIntoDom(React.createElement(TwoLayerHarness, {
    outerCounts,
    innerCountsO1,
    innerCountsO2,
    outerRest,
    ref: inst => {
      apiHolder.instance = inst;
    }
  }));
  // The ref is attached to the class component instance; React passes it.
  await waitFor(
    () => container.querySelector('[data-outer="O1"]') && container.querySelector('[data-panel="O1-X"]'),
    {label: 'O1 + inner X initial'}
  );
  t.equal(outerCounts.mount.O1, 1, 'outer O1 mounted');
  t.equal(innerCountsO1.mount['O1-X'], 1, 'inner O1/X mounted directly');
  t.notOk(container.querySelector('[data-outer="O2"]'), 'O2 not mounted initially');

  // Slow the OUTER transition so the inner serialized handoff can finish while
  // the outer panel is still visibly closing.
  setSimDuration(outerCollapseEl(container), 700);

  // Trigger both switches in one batched update, via the real buttons.
  act(() => {
    container.querySelector('[data-outer-switch]').dispatchEvent(new window.MouseEvent('click', {bubbles: true}));
    container.querySelector('[data-inner-switch="O1"]').dispatchEvent(new window.MouseEvent('click', {bubbles: true}));
  });

  // Inner O1 X -> Y must complete its own close-then-open handoff first.
  await waitFor(
    () => container.querySelector('[data-panel="O1-Y"]')
      && container.querySelector('.inner-collapse')
      && container.querySelector('[data-outer="O1"] .inner-collapse').style.height === 'auto',
    {timeout: 4000, label: 'inner O1 Y settled'}
  );
  t.equal(innerCountsO1.mount['O1-X'], 1, 'inner X mounted once');
  t.equal(innerCountsO1.unmount['O1-X'], 1, 'inner X closed and unmounted by inner group');
  t.equal(innerCountsO1.mount['O1-Y'], 1, 'inner Y mounted after X fully closed');

  // At this point the outer panel is still mid-close: the inner completion must
  // NOT have advanced the outer handoff.
  const outerNodeNow = outerCollapseEl(container);
  const outerHeightNow = simulateHeight(outerNodeNow);
  t.ok(outerHeightNow > 5 && outerHeightNow < 300, `outer O1 still mid-close (h=${outerHeightNow.toFixed(1)})`);
  t.ok(container.querySelector('[data-outer="O1"]'), 'outer O1 subtree still mounted');
  t.notOk(container.querySelector('[data-outer="O2"]'), 'outer O2 not mounted until outer reaches zero');
  t.equal(outerRest.filter(p => p.isFullyClosed === true && p.isOpened === false).length, 0, 'outer closed rest has not fired yet (inner events do not complete outer handoff)');
  t.equal(apiHolder.instance.state.outerKey, 'O2', 'controlled outer activeKey already says O2');

  // Now the outer reaches zero and hands over to O2.
  await waitFor(
    () => container.querySelector('[data-outer="O2"]')
      && outerCollapseEl(container).style.height === 'auto'
      && container.querySelector('[data-panel="O2-X"]'),
    {timeout: 5000, label: 'outer O2 mounted and its inner X shown'}
  );
  t.equal(outerCounts.unmount.O1, 1, 'outer O1 unmounted after its real close');
  t.equal(outerCounts.mount.O2, 1, 'outer O2 mounted');
  t.equal(innerCountsO1.unmount['O1-Y'], 1, 'O1 inner Y torn down with outer O1');
  t.equal(innerCountsO2.mount['O2-X'], 1, 'O2 own inner group shows its initial X directly');
  t.ok(outerRest.some(p => p.isFullyClosed === true && p.isOpened === false), 'outer group received its own closed rest');

  unmountDom();
});


// ---------------------------------------------------------------------------
// Exports / entry wiring
// ---------------------------------------------------------------------------

test('CollapseGroup exports and package entry wiring', t => {
  t.equal(typeof CollapseGroup, 'function', 'CollapseGroup is exported from lib/CollapseGroup');
  t.equal(typeof CollapseGroupItem, 'function', 'CollapseGroupItem is exported from lib/CollapseGroup');

  const libIndex = require('../lib');
  t.equal(libIndex.CollapseGroup, CollapseGroup, 'lib/index exposes CollapseGroup');
  t.equal(libIndex.CollapseGroupItem, CollapseGroupItem, 'lib/index exposes CollapseGroupItem');
  t.equal(typeof libIndex.Collapse, 'function', 'Collapse export preserved');
  t.equal(typeof libIndex.UnmountClosed, 'function', 'UnmountClosed export preserved as named property');
  t.equal(libIndex, libIndex.UnmountClosed, 'default export remains UnmountClosed');

  t.end();
});

// jsdom + React 17's scheduler leave an idle MessagePort handle in this
// one-shot Node process, so the event loop would otherwise stay alive after
// every assertion was reported. Exit with tape's own failure code once the
// whole run is finished.
test.onFinish(() => {
  const exitCode = test.getHarness()._exitCode || 0;
  setTimeout(() => process.exit(exitCode), 50);
});
