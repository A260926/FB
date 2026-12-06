const {
  tabbable,
  createTabbableIndex,
  createNavigationIndex,
  createTabbableNavigation,
  TabbableNavigationIndex,
} = require('../../src/index.js');
const { appendHTMLWithShadowRoots } = require('../shadow-root-utils');
const fixtures = require('../fixtures/fixtures');

// jsdom has no layout, so every visibility check is disabled (same convention
// as the existing unit tests). Shadow/slot traversal is enabled explicitly.
const options = { displayCheck: 'none', getShadowRoot: true };

const flushMutations = () =>
  new Promise((resolve) => {
    setTimeout(resolve, 0);
  });

const ids = (elements) => elements.map((element) => element.id);

const buildPanel = (html, { shadow = false } = {}) => {
  const container = document.createElement('div');
  container.id = 'panel';
  if (shadow) {
    appendHTMLWithShadowRoots(container, html, { win: window });
  } else {
    container.innerHTML = html;
  }
  document.body.appendChild(container);
  return container;
};

describe('tabbable navigation index', () => {
  afterEach(() => {
    document.body.innerHTML = '';
    jest.restoreAllMocks();
  });

  describe('API surface', () => {
    it('exposes the factory under every intended entry point', () => {
      expect(typeof createTabbableIndex).toBe('function');
      expect(createNavigationIndex).toBe(createTabbableIndex);
      expect(createTabbableNavigation).toBe(createTabbableIndex);
      expect(tabbable.createIndex).toBe(createTabbableIndex);
      expect(tabbable.createNavigationIndex).toBe(createTabbableIndex);
      expect(tabbable.createTabbableIndex).toBe(createTabbableIndex);
      expect(tabbable.TabbableNavigationIndex).toBe(TabbableNavigationIndex);

      const container = buildPanel('<button id="b1">one</button>');
      const index = tabbable.createIndex(container, {
        displayCheck: 'none',
      });

      expect(index).toBeInstanceOf(TabbableNavigationIndex);
      expect(typeof index.next).toBe('function');
      expect(typeof index.previous).toBe('function');
      expect(typeof index.refresh).toBe('function');
      expect(typeof index.dispose).toBe('function');
      index.dispose();
    });

    it('requires an Element container', () => {
      expect(() => createTabbableIndex(null)).toThrow();
      expect(() => createTabbableIndex({})).toThrow();
    });

    it('throws when used after dispose and dispose is idempotent', () => {
      const container = buildPanel('<button id="b1">one</button>');
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });

      index.dispose();
      expect(() => index.next()).toThrow(/disposed/);
      expect(() => index.previous()).toThrow(/disposed/);
      expect(() => index.refresh()).toThrow(/disposed/);
      expect(() => index.dispose()).not.toThrow();
    });
  });

  describe('ordering matches a complete tabbable query', () => {
    it('returns the same order as tabbable() for positive tabindex and DOM order', () => {
      const container = buildPanel(`
        <button id="b1">1</button>
        <input id="i1" tabindex="2" />
        <button id="b2" tabindex="1">2</button>
        <a id="a1" href="#">link</a>
      `);

      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });
      const expected = ids(tabbable(container, { displayCheck: 'none' }));

      expect(expected).toEqual(['b2', 'i1', 'b1', 'a1']);
      expect(ids(index.getItems())).toEqual(expected);
      expect(index.getItems()).toEqual(
        tabbable(container, {
          displayCheck: 'none',
        })
      );

      const walked = [];
      let node = index.next();
      while (node) {
        walked.push(node.id);
        node = index.next();
      }
      expect(walked).toEqual(expected);
      index.dispose();
    });

    it('matches tabbable() across shadow roots and slot assignment', () => {
      const container = buildPanel(fixtures.shadowDomQuery, {
        shadow: true,
      });
      const caseRoot = container.querySelector('#light-shadow-tab-index');

      const index = createTabbableIndex(caseRoot, options);
      const expected = ids(tabbable(caseRoot, options));

      expect(expected).toEqual([
        'light-first',
        'light-middle',
        'light-last',
        'shadow-first',
        'shadow-middle',
        'shadow-last',
      ]);
      expect(ids(index.getItems())).toEqual(expected);

      // Every next() must return the original DOM nodes from the query.
      const staticList = tabbable(caseRoot, options);
      const visited = [];
      let node = index.next();
      while (node) {
        visited.push(node);
        node = index.next();
      }
      expect(visited).toEqual(staticList);
      visited.forEach((candidate) => {
        expect(candidate).toBeInstanceOf(window.Node);
        expect(candidate.isConnected).toBe(true);
      });
      index.dispose();
    });

    it('orders slotted content by the slot scope exactly like tabbable()', () => {
      const container = buildPanel(fixtures.shadowDomQuery, {
        shadow: true,
      });
      const caseRoot = container.querySelector('#slots-tab-index');

      const index = createTabbableIndex(caseRoot, options);
      const expected = ids(tabbable(caseRoot, options));

      expect(expected).toEqual([
        'light-1',
        'shadow-1',
        'shadow-2',
        'light-2',
        'shadow-3',
        'light-3',
      ]);
      expect(ids(index.getItems())).toEqual(expected);
      index.dispose();
    });

    it('supports includeContainer', () => {
      const container = buildPanel(
        '<div id="panel" tabindex="0"><button id="b1">x</button></div>'
      );
      // buildPanel already wraps in #panel; use the inner div instead.
      const panel = container.querySelector('#panel');
      const index = createTabbableIndex(panel, {
        displayCheck: 'none',
        includeContainer: true,
      });

      expect(ids(index.getItems())).toEqual(['panel', 'b1']);
      expect(index.next().id).toBe('panel');
      expect(index.next().id).toBe('b1');
      expect(index.next()).toBeNull();
      index.dispose();
    });
  });

  describe('cursor navigation', () => {
    it('walks next then previous and stops at boundaries', () => {
      const container = buildPanel(`
        <button id="b1">1</button>
        <button id="b2">2</button>
        <button id="b3">3</button>
      `);
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });

      expect(index.current).toBeNull();
      expect(index.currentIndex).toBe(-1);
      expect(index.previous()).toBeNull();
      expect(index.current).toBeNull();

      expect(index.next().id).toBe('b1');
      expect(index.current.id).toBe('b1');
      expect(index.currentIndex).toBe(0);
      expect(index.next().id).toBe('b2');
      expect(index.next().id).toBe('b3');
      expect(index.next()).toBeNull();
      expect(index.current.id).toBe('b3');

      expect(index.previous().id).toBe('b2');
      expect(index.previous().id).toBe('b1');
      expect(index.previous()).toBeNull();
      expect(index.previous()).toBeNull();

      // After the start-boundary null, forward navigation resumes after b1.
      expect(index.next().id).toBe('b2');
      index.dispose();
    });

    it('can wrap around when wrap: true', () => {
      const container = buildPanel(
        '<button id="b1">1</button><button id="b2">2</button>'
      );
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
        wrap: true,
      });

      expect(index.next().id).toBe('b1');
      expect(index.next().id).toBe('b2');
      expect(index.next().id).toBe('b1');
      expect(index.previous().id).toBe('b2');
      expect(index.previous().id).toBe('b1');
      expect(index.previous().id).toBe('b2');
      index.dispose();
    });

    it('locates the successor by last position when the current node is deleted', async () => {
      const container = buildPanel(`
        <button id="a">a</button>
        <button id="b">b</button>
        <button id="c">c</button>
        <button id="d">d</button>
      `);
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });

      expect(index.next().id).toBe('a');
      expect(index.next().id).toBe('b');
      const deletedCurrent = container.querySelector('#b');
      expect(index.current).toBe(deletedCurrent);

      deletedCurrent.remove();
      await flushMutations();

      // New order is [a, c, d]; b's last slot (index 1) is now c.
      const successor = index.next();
      expect(successor.id).toBe('c');
      expect(successor).not.toBe(deletedCurrent);
      expect(index.current).toBe(container.querySelector('#c'));

      // No stale node is ever returned while continuing.
      expect(index.next().id).toBe('d');
      expect(index.previous().id).toBe('c');
      expect(ids(index.getItems())).toEqual(['a', 'c', 'd']);
      index.dispose();
    });
  });

  describe('incremental invalidation', () => {
    it('does not recollect roots during consecutive navigations without DOM changes', () => {
      const container = document.createElement('div');
      const hostA = document.createElement('div');
      hostA.id = 'host-a';
      hostA.attachShadow({ mode: 'open' }).innerHTML =
        '<input id="a1" /><input id="a2" />';
      const hostB = document.createElement('div');
      hostB.id = 'host-b';
      hostB.attachShadow({ mode: 'open' }).innerHTML = '<input id="b1" />';
      container.append(hostA, hostB);
      document.body.appendChild(container);

      const onRootCollect = jest.fn();
      const index = createTabbableIndex(container, {
        ...options,
        onRootCollect,
      });

      const rootA = hostA.shadowRoot;
      const rootB = hostB.shadowRoot;

      expect(index.getCollectionCounts().get(container)).toBe(1);
      expect(index.getCollectionCounts().get(rootA)).toBe(1);
      expect(index.getCollectionCounts().get(rootB)).toBe(1);
      expect(onRootCollect).toHaveBeenCalledTimes(3);

      for (let i = 0; i < 6; i += 1) {
        index.next();
      }
      index.previous();
      index.previous();

      expect(index.getCollectionCounts().get(container)).toBe(1);
      expect(index.getCollectionCounts().get(rootA)).toBe(1);
      expect(index.getCollectionCounts().get(rootB)).toBe(1);
      expect(onRootCollect).toHaveBeenCalledTimes(3);

      index.dispose();
    });

    it('recollects only the mutated shadow root and re-sorts existing candidates', async () => {
      const container = document.createElement('div');
      const hostA = document.createElement('div');
      hostA.id = 'host-a';
      hostA.attachShadow({ mode: 'open' }).innerHTML =
        '<input id="a1" /><input id="a2" />';
      const hostB = document.createElement('div');
      hostB.id = 'host-b';
      hostB.attachShadow({ mode: 'open' }).innerHTML = '<input id="b1" />';
      container.append(hostA, hostB);
      document.body.appendChild(container);

      const index = createTabbableIndex(container, options);
      const rootA = hostA.shadowRoot;
      const rootB = hostB.shadowRoot;

      // Mutate only shadow root B by adding a new candidate.
      const newB = document.createElement('button');
      newB.id = 'b2';
      rootB.appendChild(newB);
      await flushMutations();

      expect(index.getCollectionCounts().get(rootB)).toBe(2);
      expect(index.getCollectionCounts().get(rootA)).toBe(1);
      expect(index.getCollectionCounts().get(container)).toBe(1);

      const afterB = ids(tabbable(container, options));
      expect(ids(index.getItems())).toEqual(afterB);
      expect(ids(index.getItems())).toContain('b2');

      // Mutate shadow root A next.
      rootA.querySelector('#a1').setAttribute('tabindex', '3');
      await flushMutations();

      expect(index.getCollectionCounts().get(rootA)).toBe(2);
      expect(index.getCollectionCounts().get(rootB)).toBe(2);
      expect(index.getCollectionCounts().get(container)).toBe(1);
      expect(ids(index.getItems())).toEqual(ids(tabbable(container, options)));

      index.dispose();
    });

    it('batches same-round mutations into one root recollect', async () => {
      const container = buildPanel(`
        <fieldset id="fs">
          <legend><button id="legend-btn">legend</button></legend>
          <input id="fs-input" />
        </fieldset>
        <button id="outside">outside</button>
      `);
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });

      expect(ids(index.getItems())).toEqual([
        'legend-btn',
        'fs-input',
        'outside',
      ]);
      const rootCountBefore = index.getCollectionCounts().get(container);

      // Two synchronous mutations in the same round.
      container.querySelector('#fs').setAttribute('disabled', '');
      container.querySelector('#outside').id = 'outside-renamed';

      await flushMutations();

      expect(ids(index.getItems())).toEqual(['legend-btn', 'outside-renamed']);
      expect(ids(index.getItems())).toEqual(
        ids(tabbable(container, { displayCheck: 'none' }))
      );
      // The container root is recollected once for the whole batch.
      expect(index.getCollectionCounts().get(container)).toBe(
        rootCountBefore + 1
      );
      index.dispose();
    });

    it('picks up disabling a fieldset after creation', async () => {
      const container = buildPanel(`
        <fieldset id="fs">
          <legend><button id="legend-btn">legend</button></legend>
          <input id="fs-input" />
        </fieldset>
        <button id="outside">outside</button>
      `);
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });

      expect(ids(index.getItems())).toEqual([
        'legend-btn',
        'fs-input',
        'outside',
      ]);

      container.querySelector('#fs').disabled = true;
      await flushMutations();

      expect(ids(index.getItems())).toEqual(['legend-btn', 'outside']);
      expect(ids(index.getItems())).toEqual(
        ids(tabbable(container, { displayCheck: 'none' }))
      );

      // Re-enabling brings the fieldset input back.
      container.querySelector('#fs').disabled = false;
      await flushMutations();
      expect(ids(index.getItems())).toEqual([
        'legend-btn',
        'fs-input',
        'outside',
      ]);
      index.dispose();
    });

    it('picks up moving nodes', async () => {
      const container = buildPanel(`
        <button id="a">a</button>
        <button id="b">b</button>
        <button id="c">c</button>
      `);
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });

      index.next(); // a
      index.next(); // b
      expect(index.current.id).toBe('b');

      // Move a to the end of the panel.
      container.appendChild(container.querySelector('#a'));
      await flushMutations();

      expect(ids(index.getItems())).toEqual(['b', 'c', 'a']);
      // Cursor b survived; next returns its new successor c.
      expect(index.next().id).toBe('c');
      expect(index.next().id).toBe('a');
      index.dispose();
    });

    it('picks up changing a slot name via MutationObserver and slotchange', async () => {
      const container = document.createElement('div');
      const host = document.createElement('div');
      host.id = 'slot-host';
      const shadow = host.attachShadow({ mode: 'open' });
      shadow.innerHTML = '<slot name="one"></slot><input id="shadow-static" />';
      const lightOne = document.createElement('input');
      lightOne.id = 'light-one';
      lightOne.setAttribute('slot', 'one');
      const lightTwo = document.createElement('input');
      lightTwo.id = 'light-two';
      lightTwo.setAttribute('slot', 'two');
      host.append(lightOne, lightTwo);
      container.appendChild(host);
      document.body.appendChild(container);

      const index = createTabbableIndex(container, options);
      expect(ids(index.getItems())).toEqual(['light-one', 'shadow-static']);

      const slot = shadow.querySelector('slot');
      slot.setAttribute('name', 'two');
      await flushMutations();

      expect(ids(index.getItems())).toEqual(['light-two', 'shadow-static']);
      expect(ids(index.getItems())).toEqual(ids(tabbable(container, options)));
      index.dispose();
    });

    it('picks up changing a light node slot attribute', async () => {
      const container = document.createElement('div');
      const host = document.createElement('div');
      host.id = 'slot-attr-host';
      const shadow = host.attachShadow({ mode: 'open' });
      // Slot order in the shadow tree is "a" then "b".
      shadow.innerHTML = '<slot name="a"></slot><slot name="b"></slot>';
      // Light tree order is x then y, but they are assigned crosswise.
      const nodeX = document.createElement('input');
      nodeX.id = 'x';
      nodeX.setAttribute('slot', 'b');
      const nodeY = document.createElement('input');
      nodeY.id = 'y';
      nodeY.setAttribute('slot', 'a');
      host.append(nodeX, nodeY);
      container.appendChild(host);
      document.body.appendChild(container);

      const index = createTabbableIndex(container, options);
      expect(ids(index.getItems())).toEqual(['y', 'x']);

      // Move y from slot "a" into slot "b": slot a becomes empty and slot b
      // now holds [x, y] in light-tree order, flipping the observed order.
      nodeY.setAttribute('slot', 'b');
      await flushMutations();

      expect(ids(index.getItems())).toEqual(['x', 'y']);
      expect(ids(index.getItems())).toEqual(ids(tabbable(container, options)));
      index.dispose();
    });

    it('next() commits an observer batch that has been marked but not yet refreshed', async () => {
      const container = buildPanel(`
        <button id="a">a</button>
        <button id="b">b</button>
        <button id="c">c</button>
      `);
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });
      expect(index.next().id).toBe('a');
      expect(index.next().id).toBe('b');

      // Synchronous same-round mutation.
      container.querySelector('#b').disabled = true;

      // Let the MutationObserver deliver its records (which marks scopes
      // dirty and schedules the coalesced batch refresh as a microtask), but
      // do not wait for the scheduled refresh itself.
      await Promise.resolve();

      // Reading next must reconcile the pending invalidation first.
      expect(index.next().id).toBe('c');
      expect(ids(index.getItems())).toEqual(['a', 'c']);
      index.dispose();
    });

    it('picks up replacing shadow root content', async () => {
      const container = document.createElement('div');
      const host = document.createElement('div');
      host.id = 'content-host';
      const shadow = host.attachShadow({ mode: 'open' });
      shadow.innerHTML = '<input id="old-shadow-input" />';
      container.appendChild(host);
      document.body.appendChild(container);

      const index = createTabbableIndex(container, options);
      expect(ids(index.getItems())).toEqual(['old-shadow-input']);

      shadow.innerHTML =
        '<button id="new-shadow-button">new</button><input id="new-shadow-input" />';
      await flushMutations();

      expect(ids(index.getItems())).toEqual([
        'new-shadow-button',
        'new-shadow-input',
      ]);
      expect(ids(index.getItems())).toEqual(ids(tabbable(container, options)));
      index.dispose();
    });

    it('tracks the container being disconnected from the document', async () => {
      const container = buildPanel('<button id="b1">1</button>');
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });
      const countBefore = index.getCollectionCounts().get(container);

      container.remove();
      await flushMutations();

      // The disconnect record is observed at document level and invalidates
      // the container root scope.
      expect(index.getCollectionCounts().get(container)).toBe(countBefore + 1);
      // The index still agrees with a fresh static query on the detached tree.
      expect(ids(index.getItems())).toEqual(
        ids(tabbable(container, { displayCheck: 'none' }))
      );

      document.body.appendChild(container);
      await flushMutations();
      expect(ids(index.getItems())).toEqual(['b1']);
      index.dispose();
    });

    it('refresh() reconciles invalidated scopes and is chainable', async () => {
      const container = buildPanel(
        '<button id="b1">1</button><button id="b2">2</button>'
      );
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });

      container.querySelector('#b2').setAttribute('disabled', '');
      await flushMutations();
      expect(index.refresh()).toBe(index);
      expect(ids(index.getItems())).toEqual(['b1']);
      index.dispose();
    });
  });

  describe('dispose releases observers and listeners', () => {
    it('disconnects the observer and removes slotchange listeners', () => {
      const container = document.createElement('div');
      const host = document.createElement('div');
      host.attachShadow({ mode: 'open' }).innerHTML =
        '<slot name="x"></slot><input id="s" />';
      const slotted = document.createElement('input');
      slotted.setAttribute('slot', 'x');
      host.appendChild(slotted);
      container.appendChild(host);
      document.body.appendChild(container);

      const disconnectSpy = jest.spyOn(
        MutationObserver.prototype,
        'disconnect'
      );
      const removeEventListenerSpy = jest.spyOn(
        EventTarget.prototype,
        'removeEventListener'
      );

      const index = createTabbableIndex(container, options);
      expect(disconnectSpy).not.toHaveBeenCalled();

      index.dispose();

      expect(disconnectSpy).toHaveBeenCalledTimes(1);
      expect(removeEventListenerSpy).toHaveBeenCalledWith(
        'slotchange',
        expect.any(Function)
      );
    });

    it('supports repeated mount/dispose cycles without leaking observers', async () => {
      const disconnectSpy = jest.spyOn(
        MutationObserver.prototype,
        'disconnect'
      );

      for (let cycle = 0; cycle < 5; cycle += 1) {
        const container = buildPanel(`
          <button id="cycle-${cycle}-a">a</button>
          <button id="cycle-${cycle}-b">b</button>
        `);
        const index = createTabbableIndex(container, {
          displayCheck: 'none',
        });
        expect(index.next().id).toBe(`cycle-${cycle}-a`);
        expect(index.next().id).toBe(`cycle-${cycle}-b`);
        index.dispose();
      }

      expect(disconnectSpy).toHaveBeenCalledTimes(5);

      // A fresh index after the cycles still works and observes correctly.
      const container = buildPanel('<button id="final">final</button>');
      const index = createTabbableIndex(container, {
        displayCheck: 'none',
      });
      expect(index.next().id).toBe('final');
      container.querySelector('#final').setAttribute('disabled', '');
      await flushMutations();
      expect(ids(index.getItems())).toEqual([]);
      index.dispose();
      expect(disconnectSpy).toHaveBeenCalledTimes(6);
    });
  });

  describe('static API isolation', () => {
    it('does not change tabbable() results after index use and disposal', () => {
      const html = `
        <button id="b1">1</button>
        <input id="i1" tabindex="1" />
        <fieldset id="fs" disabled>
          <legend><button id="lb">l</button></legend>
          <input id="fi" />
        </fieldset>
        <a id="a1" href="#">a</a>
      `;
      const container = buildPanel(html);
      const before = ids(tabbable(container, { displayCheck: 'none' }));

      const index = createTabbableIndex(container, {
        displayCheck: 'none',
        getShadowRoot: true,
      });
      index.next();
      index.next();
      index.refresh();
      index.dispose();

      const after = ids(tabbable(container, { displayCheck: 'none' }));
      expect(after).toEqual(before);
      expect(after).toEqual(['i1', 'b1', 'lb', 'a1']);

      // The static function remains a plain query with no shared cache state.
      expect(tabbable(container, { displayCheck: 'none' })).toHaveLength(
        before.length
      );
    });
  });
});
