'use strict';

// Regression tests for choosing the creation document of every node kind
// while one patch function interleaves roots living in different documents.
//
// Each document's createElement/createElementNS/createTextNode/createComment
// methods are wrapped, so the tests observe which document's factory actually
// built a node. Final ownerDocument is checked as well: domino (like browsers)
// adopts nodes on insertion, so only the call records can prove that a node
// was born in the right document instead of being moved there afterwards.

const path = require('node:path');
const domino = require(path.resolve(__dirname, '../vendor/domino'));
const {
  init,
  h,
  attachTo,
  currentOwnerDocument
} = require(path.resolve(__dirname, '../.task-build/index.js'));

const SVG_NS = 'http://www.w3.org/2000/svg';
const FACTORY_METHODS = [
  'createElement',
  'createElementNS',
  'createTextNode',
  'createComment'
];

function createHarness() {
  const patch = init([]);
  const documents = [];

  function makeDocument(name, html) {
    const win = domino.createWindow(html);
    const doc = win.document;
    const calls = [];
    for (const method of FACTORY_METHODS) {
      const original = doc[method].bind(doc);
      Object.defineProperty(doc, method, {
        configurable: true,
        writable: true,
        value(...args) {
          const node = original(...args);
          calls.push({ method, doc, name, args: args.slice(), node });
          return node;
        }
      });
    }
    const entry = { name, win, doc, calls };
    documents.push(entry);
    return entry;
  }

  const docA = makeDocument('A', '<html><body></body></html>');
  const docB = makeDocument('B', '<html><body></body></html>');
  const docC = makeDocument('C', '<html><body></body></html>');

  // Calls recorded on `doc` after the test took its snapshot.
  function callsSince(doc, mark) {
    return doc.calls.slice(mark.get(doc.doc));
  }

  function mark() {
    const snapshot = new Map();
    for (const entry of documents) snapshot.set(entry.doc, entry.calls.length);
    return snapshot;
  }

  function tags(entry, method, since) {
    const calls = since ? callsSince(entry, since) : entry.calls;
    return calls
      .filter((call) => call.method === method)
      .map((call) => call.args[method === 'createElementNS' ? 1 : 0]);
  }

  function nsTags(entry, since) {
    const calls = since ? callsSince(entry, since) : entry.calls;
    return calls
      .filter((call) => call.method === 'createElementNS')
      .map((call) => [call.args[0], call.args[1]]);
  }

  function texts(entry, since) {
    return tags(entry, 'createTextNode', since);
  }

  function comments(entry, since) {
    return tags(entry, 'createComment', since);
  }

  function mount(entry, tagName) {
    const container = entry.doc.createElement(tagName);
    entry.doc.body.appendChild(container);
    return container;
  }

  function target(entry, tagName) {
    const container = entry.doc.createElement(tagName);
    entry.doc.body.appendChild(container);
    return container;
  }

  return {
    patch,
    documents,
    docA,
    docB,
    docC,
    mark,
    tags,
    nsTags,
    texts,
    comments,
    mount,
    target
  };
}

exports.creation = function creation(assert) {
  const {
    patch,
    docA,
    docB,
    docC,
    mount,
    target,
    tags,
    nsTags,
    texts,
    mark
  } = createHarness();
  const mountA = mount(docA, 'div');
  const targetB = target(docB, 'aside');
  const targetC = target(docC, 'section');
  // Ignore the mount/target containers created while arranging the test.
  const since = mark();

  const view = patch(
    mountA,
    h('div#root', [
      h('span.lead', { key: 'lead' }, 'Hello'),
      h('p', { key: 'p' }, [h('b', 'B')]),
      attachTo(
        targetB,
        h('div.panel', { key: 'panel' }, [
          h('h2', 'Panel'),
          attachTo(
            targetC,
            h('div.nested', { key: 'nested' }, [h('em', 'Nested')])
          )
        ])
      )
    ])
  );

  // The ordinary root and every logical child belong to document A,
  // including the placeholder standing in for the attachTo vnode.
  assert.equal(view.elm.ownerDocument, docA.doc);
  const logicalChildren = view.elm.childNodes;
  assert.equal(logicalChildren.length, 3);
  const outerPlaceholder = logicalChildren[2];
  assert.equal(outerPlaceholder.tagName, 'SPAN');
  assert.equal(outerPlaceholder.ownerDocument, docA.doc);

  // The real panel subtree lives in document B; its own nested
  // placeholder stays in the panel's document (B).
  assert.equal(targetB.childNodes.length, 1);
  const panel = targetB.firstChild;
  assert.equal(panel.ownerDocument, docB.doc);
  assert.equal(panel.querySelector('h2').ownerDocument, docB.doc);
  const nestedPlaceholder = panel.childNodes[1];
  assert.equal(nestedPlaceholder.tagName, 'SPAN');
  assert.equal(nestedPlaceholder.ownerDocument, docB.doc);

  // The nested attachTo overrides the panel's document with target C.
  assert.equal(targetC.childNodes.length, 1);
  const nested = targetC.firstChild;
  assert.equal(nested.ownerDocument, docC.doc);
  assert.equal(nested.querySelector('em').ownerDocument, docC.doc);

  // Factory call records: HTML elements per document, in creation order.
  assert.deepEqual(tags(docA, 'createElement', since), [
    'div',
    'span',
    'p',
    'b',
    'span'
  ]);
  assert.deepEqual(tags(docB, 'createElement', since), [
    'div',
    'h2',
    'span'
  ]);
  assert.deepEqual(tags(docC, 'createElement', since), ['div', 'em']);

  // Text nodes follow the same document rule.
  assert.deepEqual(texts(docA, since), ['Hello', 'B']);
  assert.deepEqual(texts(docB, since), ['Panel']);
  assert.deepEqual(texts(docC, since), ['Nested']);

  // This view only creates HTML nodes, no SVG namespaced nodes or comments.
  for (const entry of [docA, docB, docC]) {
    assert.equal(nsTags(entry, since).length, 0);
    assert.equal(tags(entry, 'createComment', since).length, 0);
  }

  // Every recorded factory call produced a node already owned by the
  // document whose method was used (no create-then-adopt).
  for (const entry of [docA, docB, docC]) {
    for (const call of entry.calls.slice(since.get(entry.doc))) {
      assert.equal(call.node.ownerDocument, entry.doc);
    }
  }
};

exports.incremental = function incremental(assert) {
  const {
    patch,
    docA,
    docB,
    mount,
    target,
    mark,
    tags,
    nsTags,
    texts,
    comments
  } = createHarness();
  const mountA = mount(docA, 'div');
  const targetB = target(docB, 'aside');

  let view = patch(
    mountA,
    h('div#root', [
      h('ul', { key: 'ul' }, [h('li', { key: 'one' }, 'One')]),
      attachTo(
        targetB,
        h('section.panel', { key: 'panel' }, [
          h('header', { key: 'hdr' }, 'Header')
        ])
      )
    ])
  );

  const panel = targetB.firstChild;
  const header = panel.firstChild;
  const placeholder = view.elm.childNodes[1];
  const snapshot = mark();

  // Later patch: the external panel gains SVG, text and comment nodes,
  // while the ordinary root gains another list item.
  view = patch(
    view,
    h('div#root', [
      h('ul', { key: 'ul' }, [
        h('li', { key: 'one' }, 'One'),
        h('li', { key: 'two' }, 'Two')
      ]),
      attachTo(
        targetB,
        h('section.panel', { key: 'panel' }, [
          h('header', { key: 'hdr' }, 'Header'),
          h(
            'svg',
            { key: 'svg' },
            [h('g', { key: 'g' }, [h('title', 'T')])]
          ),
          'panel text',
          h('!', { key: 'note' }, 'a note')
        ])
      )
    ])
  );

  // The existing panel, header and placeholder are reused, not rebuilt.
  assert.equal(targetB.firstChild, panel);
  assert.equal(panel.firstChild, header);
  assert.equal(view.elm.childNodes[1], placeholder);
  assert.deepEqual(tags(docB, 'createElement', snapshot), []);
  assert.deepEqual(tags(docA, 'createElement', snapshot), ['li']);

  // The new SVG subtree was born through createElementNS in document B.
  const svg = panel.querySelector('svg');
  assert.equal(svg.ownerDocument, docB.doc);
  assert.equal(panel.querySelector('g').ownerDocument, docB.doc);
  assert.equal(panel.querySelector('title').ownerDocument, docB.doc);
  assert.deepEqual(nsTags(docB, snapshot), [
    [SVG_NS, 'svg'],
    [SVG_NS, 'g'],
    [SVG_NS, 'title']
  ]);

  // New text and comment nodes added to the panel use document B too.
  const panelText = Array.from(panel.childNodes).find(
    (node) => node.nodeType === 3 && node.data === 'panel text'
  );
  const panelComment = Array.from(panel.childNodes).find(
    (node) => node.nodeType === 8
  );
  assert.ok(panelText);
  assert.equal(panelText.ownerDocument, docB.doc);
  assert.ok(panelComment);
  assert.equal(panelComment.ownerDocument, docB.doc);
  assert.equal(panelComment.nodeValue, 'a note');
  assert.deepEqual(texts(docB, snapshot), ['T', 'panel text']);
  assert.deepEqual(comments(docB, snapshot), ['a note']);

  // New ordinary-root content still uses document A, and nothing leaked
  // into document B's factories.
  const newItem = view.elm.querySelector('li.two') ||
    Array.from(view.elm.querySelectorAll('li')).find(
      (li) => li.textContent === 'Two'
    );
  assert.equal(newItem.ownerDocument, docA.doc);
  assert.deepEqual(texts(docA, snapshot), ['Two']);
  assert.deepEqual(comments(docA, snapshot), []);
  for (const call of docB.calls.slice(snapshot.get(docB.doc))) {
    assert.equal(call.node.ownerDocument, docB.doc);
  }
};

exports.reentrant = function reentrant(assert) {
  const { patch, docA, docB, mount, mark, tags, texts } = createHarness();
  const mountA = mount(docA, 'div');
  const mountB = mount(docB, 'div');

  let viewA = patch(
    mountA,
    h('div#rootA', [h('div.slot', { key: 'slot' }, [])])
  );
  let viewB = patch(
    mountB,
    h('div#rootB', [h('span', { key: 'span' }, 'B-root')])
  );
  const snapshot = mark();

  // A newly created vnode's init hook synchronously patches the other
  // document's root. After it returns, the outer walk must keep creating
  // in document A, including the text sibling and the paragraph after
  // the hook vnode.
  viewA = patch(
    viewA,
    h('div#rootA', [
      h('div.slot', { key: 'slot' }, [
        h('div.hook', {
          key: 'hook',
          hook: {
            init() {
              viewB = patch(
                viewB,
                h('div#rootB', [
                  h('span', { key: 'span' }, 'B-root'),
                  h('b', { key: 'b' }, 'added from hook')
                ])
              );
            }
          }
        }),
        'slot text'
      ]),
      h('p.after', { key: 'after' }, 'after hook')
    ])
  );

  const addedInOtherRoot = viewB.elm.querySelector('b');
  assert.equal(addedInOtherRoot.ownerDocument, docB.doc);
  assert.deepEqual(tags(docB, 'createElement', snapshot), ['b']);
  assert.deepEqual(texts(docB, snapshot), ['added from hook']);

  const after = viewA.elm.querySelector('p.after');
  assert.equal(after.ownerDocument, docA.doc);
  assert.deepEqual(tags(docA, 'createElement', snapshot), ['div', 'p']);
  assert.deepEqual(texts(docA, snapshot), ['slot text', 'after hook']);

  // A throwing inner hook must not leave its document on the stack.
  // The reentrant patch below targets document B immediately before
  // the error propagates out of the outer patch.
  assert.throws(
    () =>
      patch(
        viewA,
        h('div#rootA', [
          h('div.slot', { key: 'slot' }, [
            h('div.boom', {
              key: 'boom',
              hook: {
                init() {
                  // Keep the returned vnode even though the outer patch
                  // is about to throw: the real DOM was already updated,
                  // so a stale reference would point at removed nodes.
                  viewB = patch(
                    viewB,
                    h('div#rootB', [
                      h('span', { key: 'span' }, 'B-root')
                    ])
                  );
                  throw new Error('boom from inner hook');
                }
              }
            }),
            'unreachable'
          ])
        ])
      ),
    /boom from inner hook/
  );

  // The next ordinary patch creates in document A again. Its insert hook
  // re-enters document B one more time to prove the scope is restored for
  // insert hooks as well, not only init hooks.
  viewA = patch(
    viewA,
    h('div#rootA', [
      h('div.slot', { key: 'slot' }, ['recovered']),
      h('p.ok', {
        key: 'ok',
        hook: {
          insert() {
            viewB = patch(
              viewB,
              h('div#rootB', [
                h('span', { key: 'span' }, 'B-root'),
                h('i', { key: 'marker' }, 'marker')
              ])
            );
          }
        }
      }, 'ok docA')
    ])
  );

  const recovered = viewA.elm.querySelector('p.ok');
  assert.equal(recovered.ownerDocument, docA.doc);
  assert.equal(recovered.firstChild.ownerDocument, docA.doc);
  // The decisive record: document B's factories never built the outer
  // nodes, even though B was active inside the failed inner patch.
  assert.ok(!tags(docB, 'createElement').includes('p'));
  assert.deepEqual(tags(docB, 'createElement', snapshot), ['b', 'i']);
  assert.equal(viewB.elm.querySelector('i').ownerDocument, docB.doc);
  assert.equal(currentOwnerDocument(), globalThis.document);
};
