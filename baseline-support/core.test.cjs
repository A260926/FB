const assert = require('node:assert/strict');
const { test } = require('node:test');
const { Wunderbaum } = require('../support-build/cjs/wunderbaum.js');

// Retain the real system root and real node constructors, before DOM setup.
// No source or bundle rewriting: the fixture only intercepts extension startup.
function model() {
  const stop = new Error('fixture: before browser setup');
  let tree;
  class ModelFixture extends Wunderbaum {
    _registerExtension() { tree = this; throw stop; }
  }
  try { new ModelFixture({ rowHeightPx: 20, debugLevel: 0 }); }
  catch (error) { assert.equal(error, stop); }
  assert.ok(tree?.root);
  tree.update = () => {}; // A test controls scheduling explicitly.
  tree.log = () => {};
  const attributes = {};
  tree.element = { scrollTop: 0, scrollLeft: 0, clientHeight: 100, clientWidth: 500,
    setAttribute: (name, value) => { attributes[name] = value; } };
  tree.headerElement = { clientHeight: 20, style: {} };
  tree.listContainerElement = { clientHeight: 80, style: {} };
  tree.nodeListElement = { childNodes: [], style: {} };
  tree._ariaHeaderRows = 1;
  tree.attributes = attributes;
  return tree;
}

// Only the final DOM row renderer is replaced by a recorder. Traversal,
// renumbering, visibility selection, geometry and discard remain production.
function recordRows(tree) {
  tree.visit(node => {
    node._render = function () {
      if (!this._rowElem) {
        const row = { id: tree.id + '-row-' + this.key, _wb_node: this, style: {}, closest: () => null,
          remove() { tree.nodeListElement.childNodes.splice(tree.nodeListElement.childNodes.indexOf(row), 1); } };
        this._rowElem = row;
        tree.nodeListElement.childNodes.push(row);
      }
      this._rowElem.style.top = this._rowIdx * tree.options.rowHeightPx + 'px';
    };
  });
}

function deepTree() {
  const tree = model();
  tree.addChildren([
    { key: 'a', title: 'A', expanded: true, children: [
      { key: 'b', title: 'B', expanded: true, children:
        Array.from({ length: 150 }, (_, i) => ({ key: 'd' + i, title: 'D' + i })) },
    ] },
    { key: 'c', title: 'C', expanded: true, children: [{ key: 'last', title: 'Last' }] },
  ]);
  recordRows(tree);
  tree._updateRows();
  return tree;
}

test('existing production traversal respects collapsed and filtered hierarchy', () => {
  const tree = model();
  tree.addChildren([{ key: 'a', title: 'A', expanded: true, children: [
    { key: 'b', title: 'B', expanded: true, children: [{ key: 'd', title: 'D' }] },
  ] }, { key: 'c', title: 'C' }]);
  const visible = () => { const keys = []; tree.visitRows(n => { keys.push(n.key); }); return keys; };
  assert.deepEqual(visible(), ['a', 'b', 'd', 'c']);
  assert.deepEqual(tree.findKey('d').getParentList().map(n => n.key), ['a', 'b']);
  tree.findKey('b').expanded = false;
  assert.deepEqual(visible(), ['a', 'b', 'c']);
  tree.findKey('b').expanded = true;
  tree.filterMode = 'hide';
  tree.findKey('a').subMatchCount = 1;
  tree.findKey('b').subMatchCount = 1;
  tree.findKey('d').match = 1;
  assert.deepEqual(visible(), ['a', 'b', 'd']);
  console.log('BASELINE real traversal: a,b,d,c -> a,b,c -> a,b,d');
});

test('existing production viewport virtualizes and renumbers all visible rows', () => {
  const tree = deepTree();
  assert.equal(tree.treeRowCount, 154);
  assert.equal(tree.nodeListElement.style.height, '3080px');
  assert.equal(tree.attributes['aria-rowcount'], '155');
  assert.equal(tree.findKey('d100')._rowIdx, 102);
  assert.ok(tree.nodeListElement.childNodes.length < 80);
  assert.ok(tree.findKey('a')._rowElem);
  tree.element.scrollTop = 1805;
  tree._updateRows({ newNodesOnly: true });
  assert.equal(tree.getTopmostVpNode(false).key, 'd88');
  assert.equal(tree.getTopmostVpNode(true).key, 'd89');
  assert.equal(tree.findKey('a')._rowElem, undefined);
  assert.equal(tree.treeRowCount, 154);
  console.log('BASELINE 154 rows; height 3080; partial d88/full d89; old row discarded');
});

test('existing production scrollTo accounts for the column header and avoids no-op movement', () => {
  const tree = deepTree();
  const node = tree.findKey('d59'); // index 61, rowTop including header = 1240
  tree.scrollTo(node);
  assert.equal(tree.element.scrollTop, 1162);
  tree.scrollTo(node);
  assert.equal(tree.element.scrollTop, 1162);
  tree.scrollTo(tree.findKey('a'));
  assert.equal(tree.element.scrollTop, -2); // Fixture has no browser's clamp to zero.
  console.log('BASELINE scrollTo 1162; repeated call unchanged; top raw -2');
});

test('existing external breadcrumb already emits the top complete rows ancestor path', () => {
  const tree = deepTree();
  tree.element.scrollTop = 45;
  const appended = [];
  tree.breadcrumb = { set innerHTML(_) { appended.length = 0; },
    append(...items) { appended.push(...items); } };
  tree._createNodeIcon = () => null;
  const previousDocument = global.document;
  global.document = { createElement: () => ({ dataset: {}, classList: { add() {} } }) };
  try { tree._updateTopBreadcrumb(); }
  finally { global.document = previousDocument; }
  assert.deepEqual(appended.filter(n => typeof n === 'object').map(n => n.dataset.key), ['a', 'b']);
  assert.equal(tree.treeRowCount, 154);
  assert.equal(tree.nodeListElement.style.height, '3080px');
  console.log('BASELINE existing external breadcrumb a,b; model height unchanged');
});

test('existing production column layout publishes shared offsets and widths', () => {
  const tree = model();
  tree.columns = [{ id: '*', title: 'Name', width: '120px' },
    { id: 'size', title: 'Size', width: '*' }];
  tree._updateColumnWidths();
  assert.deepEqual(tree.columns.map(c => [c._ofsPx, c._widthPx]), [[0, 120], [120, 379]]);
  assert.equal(tree.headerElement.style.width, '499px');
  assert.equal(tree.listContainerElement.style.width, '499px');
  console.log('BASELINE columns 120+379; header/list width 499');
});
