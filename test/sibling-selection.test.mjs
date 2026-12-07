import {test} from 'node:test';
import assert from 'node:assert/strict';
import {Schema, Slice, Fragment} from 'prosemirror-model';
import {EditorState, Selection, TextSelection, NodeSelection} from 'prosemirror-state';
import {history, undo, redo, undoDepth, redoDepth, closeHistory} from 'prosemirror-history';
import {schema, fixture, position, paragraph} from '../task_support/fixture.mjs';
import {SiblingSelection, replaceSiblingBlocks} from '../app/sibling-selection.mjs';

// ---------------------------------------------------------------------------
// Test harness helpers
// ---------------------------------------------------------------------------

function createEnv(withHistory = true) {
  let state = EditorState.create({doc: fixture(), plugins: withHistory ? [history()] : []});
  const dispatch = tr => {
    state = state.apply(tr);
    state.doc.check();
    return tr;
  };
  return {
    get state() { return state; },
    dispatch
  };
}

function selectedTexts(sel) {
  const slice = sel.content();
  return Array.from({length: slice.content.childCount}, (_, i) => slice.content.child(i).textContent);
}

// Assert that the current SiblingSelection spans exactly the given ids (in
// document order) with the requested drag direction.
function assertRangeForIds(state, ids, reversed) {
  const sel = state.selection;
  assert.ok(sel instanceof SiblingSelection,
    `expected SiblingSelection, got ${sel.constructor.name} (${JSON.stringify(sel.toJSON())})`);
  const ordered = [...ids].sort((x, y) => position(state.doc, x) - position(state.doc, y));
  const firstPos = position(state.doc, ordered[0]);
  const lastPos = position(state.doc, ordered[ordered.length - 1]);
  const expectedTo = lastPos + state.doc.nodeAt(lastPos).nodeSize;
  assert.equal(sel.from, firstPos, 'range start');
  assert.equal(sel.to, expectedTo, 'range end');
  if (reversed) {
    assert.equal(sel.anchor, expectedTo, 'reverse anchor is the upper edge');
    assert.equal(sel.head, firstPos, 'reverse head is the lower edge');
    assert.ok(sel.anchor > sel.head, 'direction is reverse');
  } else {
    assert.equal(sel.anchor, firstPos, 'forward anchor is the lower edge');
    assert.equal(sel.head, expectedTo, 'forward head is the upper edge');
    assert.ok(sel.anchor <= sel.head, 'direction is forward');
  }
  assert.deepEqual(selectedTexts(sel), ordered.map(id => state.doc.nodeAt(position(state.doc, id)).textContent));
  return sel;
}

function closedBlockSlice(nodes) {
  return new Slice(Fragment.from(nodes), 0, 0);
}

// ---------------------------------------------------------------------------
// Group 1: construction, validation, content, equality, JSON round-trip
// ---------------------------------------------------------------------------

test('SIBLING_SELECTION: create/validate/content/eq/JSON', () => {
  const doc = fixture();
  const b = position(doc, 'bravo');   // 16
  const c = position(doc, 'charlie'); // 23
  const inner = position(doc, 'inner'); // 8
  const outer = position(doc, 'outer'); // 0
  const tail = position(doc, 'tail');  // 41

  // The headline example: charlie is the anchor block, bravo the head block.
  const reversed = SiblingSelection.create(doc, c, b);
  assert.equal(reversed.toJSON().type, 'siblingBlocks');
  assert.equal(reversed.from, b, 'from is the earlier block start, not an input endpoint');
  assert.equal(reversed.to, c + doc.nodeAt(c).nodeSize, 'to is the later block end');
  assert.equal(reversed.anchor, reversed.to, 'reverse: anchor = range end');
  assert.equal(reversed.head, reversed.from, 'reverse: head = range start');
  assert.deepEqual(selectedTexts(reversed), ['bravo', 'charlie']);
  const json = reversed.toJSON();
  assert.deepEqual(json, {type: 'siblingBlocks', anchorBlock: c, headBlock: b});
  // alpha (preceding sibling), south (after inner) and tail (top level) excluded.
  assert.ok(reversed.from > position(doc, 'alpha'));
  assert.ok(reversed.to < position(doc, 'south'));
  assert.ok(reversed.to < tail);

  // Forward direction swaps anchor/head but keeps the same range.
  const forward = SiblingSelection.create(doc, b, c);
  assert.equal(forward.from, reversed.from);
  assert.equal(forward.to, reversed.to);
  assert.equal(forward.anchor, forward.from);
  assert.equal(forward.head, forward.to);
  assert.ok(!reversed.eq(forward), 'eq distinguishes direction');
  assert.ok(forward.eq(SiblingSelection.create(doc, b, c)), 'same direction/range is equal');
  assert.ok(!reversed.eq(forward) === true);

  // Equal positions select exactly one block (and are forward-oriented).
  const one = SiblingSelection.create(doc, b, b);
  assert.equal(one.from, b);
  assert.equal(one.to, b + doc.nodeAt(b).nodeSize);
  assert.equal(one.anchor, one.from);
  assert.equal(one.head, one.to);
  assert.deepEqual(selectedTexts(one), ['bravo']);

  // A whole nested blockquote is a single sibling block of outer.
  const wholeInner = SiblingSelection.create(doc, inner, inner);
  assert.equal(wholeInner.from, inner);
  assert.equal(wholeInner.to, inner + doc.nodeAt(inner).nodeSize);
  const innerSlice = wholeInner.content();
  assert.equal(innerSlice.openStart, 0, 'content slice is closed');
  assert.equal(innerSlice.openEnd, 0, 'content slice is closed');
  assert.equal(innerSlice.content.childCount, 1);
  assert.equal(innerSlice.content.firstChild.type.name, 'blockquote');
  assert.equal(innerSlice.content.firstChild.attrs.id, 'inner', 'attributes preserved');
  assert.equal(innerSlice.content.firstChild.childCount, 3, 'internal structure preserved');
  assert.deepEqual(
    innerSlice.content.firstChild.content.toJSON().map(n => n.attrs.id),
    ['alpha', 'bravo', 'charlie']
  );

  // Top-level siblings: outer blockquote and tail paragraph together.
  const top = SiblingSelection.create(doc, outer, tail);
  assert.equal(top.from, 0);
  assert.equal(top.to, doc.content.size);
  assert.equal(top.anchor, top.from);
  assert.equal(top.head, top.to);
  const topSlice = top.content();
  assert.equal(topSlice.openStart + topSlice.openEnd, 0);
  assert.deepEqual(topSlice.content.toJSON().map(n => n.attrs.id), ['outer', 'tail']);

  // content() is a closed Slice preserving attributes/order/structure.
  const slice = reversed.content();
  assert.ok(slice instanceof Slice);
  assert.equal(slice.openStart, 0);
  assert.equal(slice.openEnd, 0);
  assert.equal(slice.content.childCount, 2);
  assert.equal(slice.content.child(0).attrs.id, 'bravo');
  assert.equal(slice.content.child(1).attrs.id, 'charlie');

  // Validation: every invalid input raises RangeError.
  const crossParent = () => SiblingSelection.create(doc, position(doc, 'north'), b);
  assert.throws(crossParent, RangeError, 'cross-parent rejected');
  assert.throws(() => SiblingSelection.create(doc, b + 1, b), RangeError, 'text start rejected');
  assert.throws(() => SiblingSelection.create(doc, b + 2, b + 2), RangeError, 'text interior rejected');
  assert.throws(() => SiblingSelection.create(doc, 9999, b), RangeError, 'out of range rejected');
  assert.throws(() => SiblingSelection.create(doc, -1, b), RangeError, 'negative rejected');
  assert.throws(() => SiblingSelection.create(doc, 1.5, b), RangeError, 'non-integer rejected');

  // A genuine inline (non-block) node position is rejected too.
  const inlineSchema = new Schema({nodes: {
    doc: {content: 'block+'},
    paragraph: {group: 'block', content: 'inline*'},
    text: {group: 'inline'},
    picture: {group: 'inline', inline: true, atom: true, attrs: {src: {default: ''}}}
  }});
  const inlineDoc = inlineSchema.nodeFromJSON({type: 'doc', content: [{
    type: 'paragraph',
    content: [{type: 'text', text: 'hi'}, {type: 'picture', attrs: {src: 'x.png'}}]
  }]});
  let picturePos = null;
  inlineDoc.descendants((node, pos) => { if (node.type.name === 'picture') picturePos = pos; });
  assert.ok(picturePos !== null);
  assert.throws(() => SiblingSelection.create(inlineDoc, picturePos, picturePos), RangeError,
    'inline node boundary rejected');

  // Selection.fromJSON registry round-trip (type siblingBlocks), including
  // through EditorState.fromJSON.
  const viaSelection = Selection.fromJSON(doc, JSON.parse(JSON.stringify(json)));
  assert.ok(viaSelection instanceof SiblingSelection);
  assert.ok(viaSelection.eq(reversed));
  assert.equal(viaSelection.toJSON().type, 'siblingBlocks');
  const restoredState = EditorState.fromJSON(
    {schema, plugins: [history()]},
    {doc: doc.toJSON(), selection: json}
  );
  assert.ok(restoredState.selection instanceof SiblingSelection);
  assert.ok(restoredState.selection.eq(reversed));
  // Unknown / wrong-shape JSON still throws.
  assert.throws(() => Selection.fromJSON(doc, {type: 'siblingBlocks'}), RangeError);
  assert.throws(() => Selection.fromJSON(doc, {type: 'nope'}), RangeError);

  process.stdout.write('SIBLING_SELECTION_OK\n');
});

// ---------------------------------------------------------------------------
// Group 2: automatic mapping through state.apply and standalone bookmarks
// ---------------------------------------------------------------------------

test('SIBLING_MAPPING: structural mapping and bookmark round-trip', () => {
  const original = fixture();
  const c0 = position(original, 'charlie');
  const b0 = position(original, 'bravo');

  function setup() {
    const env = createEnv();
    const s0 = env.state;
    env.dispatch(s0.tr.setSelection(SiblingSelection.create(s0.doc, c0, b0)));
    return env;
  }

  // (a) Insert before the range: pure translation, same blocks/direction.
  {
    const env = setup();
    const sel = env.state.selection;
    const tr = env.state.tr.insert(0, paragraph('remote', 'remote'));
    const mapping = tr.mapping;
    env.dispatch(tr);
    assertRangeForIds(env.state, ['bravo', 'charlie'], true);
    const bookmarked = sel.getBookmark().map(mapping).resolve(env.state.doc);
    assert.ok(bookmarked instanceof SiblingSelection);
    assert.ok(bookmarked.eq(env.state.selection));
  }

  // (b) Insert a sibling exactly at the left boundary: new block excluded.
  {
    const env = setup();
    const sel = env.state.selection;
    const tr = env.state.tr.insert(sel.from, paragraph('edge-left', 'edge-left'));
    const mapping = tr.mapping;
    env.dispatch(tr);
    assertRangeForIds(env.state, ['bravo', 'charlie'], true);
    assert.ok(env.state.doc.nodeAt(position(env.state.doc, 'edge-left')));
    const bookmarked = sel.getBookmark().map(mapping).resolve(env.state.doc);
    assert.ok(bookmarked instanceof SiblingSelection);
    assert.ok(bookmarked.eq(env.state.selection));
  }

  // (c) Insert a sibling exactly at the right boundary: new block excluded.
  {
    const env = setup();
    const sel = env.state.selection;
    const tr = env.state.tr.insert(sel.to, paragraph('edge-right', 'edge-right'));
    const mapping = tr.mapping;
    env.dispatch(tr);
    assertRangeForIds(env.state, ['bravo', 'charlie'], true);
    const bookmarked = sel.getBookmark().map(mapping).resolve(env.state.doc);
    assert.ok(bookmarked instanceof SiblingSelection);
    assert.ok(bookmarked.eq(env.state.selection));
  }

  // (d) Insert inside the range (between bravo and charlie): included.
  {
    const env = setup();
    const sel = env.state.selection;
    const charliePos = position(env.state.doc, 'charlie');
    const tr = env.state.tr.insert(charliePos, paragraph('inside', 'inside'));
    const mapping = tr.mapping;
    env.dispatch(tr);
    assertRangeForIds(env.state, ['bravo', 'inside', 'charlie'], true);
    const bookmarked = sel.getBookmark().map(mapping).resolve(env.state.doc);
    assert.ok(bookmarked instanceof SiblingSelection);
    assert.ok(bookmarked.eq(env.state.selection));
    assert.deepEqual(selectedTexts(bookmarked), ['bravo', 'inside', 'charlie']);
  }

  // (e) Edit text inside a selected paragraph: blocks and direction survive.
  {
    const env = setup();
    const sel = env.state.selection;
    const bravoPos = position(env.state.doc, 'bravo');
    const edit = new Slice(Fragment.from(schema.text('X')), 0, 0);
    const tr = env.state.tr.replace(bravoPos + 1, bravoPos + 1, edit);
    const mapping = tr.mapping;
    env.dispatch(tr);
    assertRangeForIds(env.state, ['bravo', 'charlie'], true);
    assert.equal(env.state.doc.nodeAt(position(env.state.doc, 'bravo')).textContent, 'Xbravo');
    // Deleting all text of charlie leaves an empty but complete block.
    const charliePos = position(env.state.doc, 'charlie');
    env.dispatch(env.state.tr.delete(charliePos + 1, charliePos + 1 + 7));
    assertRangeForIds(env.state, ['bravo', 'charlie'], true);
    assert.equal(env.state.doc.nodeAt(position(env.state.doc, 'charlie')).textContent, '');
    const bookmarked = sel.getBookmark().map(mapping).resolve(env.state.doc);
    assert.ok(bookmarked instanceof SiblingSelection);
  }

  // (f) Delete one of two selected blocks: survivors stay a full sibling
  //     range and the reverse direction (anchor on the deleted side) is kept.
  {
    const env = setup();
    const sel = env.state.selection;
    const bravoPos = position(env.state.doc, 'bravo');
    const tr = env.state.tr.delete(bravoPos, bravoPos + env.state.doc.nodeAt(bravoPos).nodeSize);
    const mapping = tr.mapping;
    env.dispatch(tr);
    const mapped = env.state.selection;
    assert.ok(mapped instanceof SiblingSelection, 'surviving charlie keeps block selection');
    assertRangeForIds(env.state, ['charlie'], true);
    assert.ok(mapped.anchor > mapped.head, 'direction preserved as reverse');
    const bookmarked = sel.getBookmark().map(mapping).resolve(env.state.doc);
    assert.ok(bookmarked instanceof SiblingSelection);
    assert.ok(bookmarked.eq(mapped));
  }

  // (g) Delete every selected block while the parent survives: fall back to a
  //     legal ordinary cursor near the mapped head (no re-attachment to alpha).
  {
    const env = setup();
    const sel = env.state.selection;
    const bravoPos = position(env.state.doc, 'bravo');
    const charliePos = position(env.state.doc, 'charlie');
    const end = charliePos + env.state.doc.nodeAt(charliePos).nodeSize;
    const tr = env.state.tr.deleteRange(bravoPos, end);
    const mapping = tr.mapping;
    env.dispatch(tr);
    assert.ok(!(env.state.selection instanceof SiblingSelection), 'all blocks gone -> normal selection');
    assert.ok(env.state.selection instanceof TextSelection);
    assert.equal(env.state.selection.empty, true);
    assert.ok(env.state.doc.nodeAt(position(env.state.doc, 'alpha')), 'unselected alpha remains');
    const bookmarked = sel.getBookmark().map(mapping).resolve(env.state.doc);
    assert.ok(!(bookmarked instanceof SiblingSelection), 'bookmark mapping also falls back');
    assert.ok(bookmarked instanceof TextSelection);
  }

  // (h) Delete the whole parent container: fall back, never continue block
  //     selection on the grandparent block that occupies the old coordinate.
  {
    const env = setup();
    const sel = env.state.selection;
    const innerPos = position(env.state.doc, 'inner');
    const innerSize = env.state.doc.nodeAt(innerPos).nodeSize;
    const tr = env.state.tr.delete(innerPos, innerPos + innerSize);
    const mapping = tr.mapping;
    env.dispatch(tr);
    assert.ok(!(env.state.selection instanceof SiblingSelection));
    assert.ok(env.state.selection instanceof TextSelection);
    assert.equal(env.state.selection.empty, true);
    assert.ok(env.state.doc.nodeAt(position(env.state.doc, 'south')));
    assert.ok(env.state.doc.nodeAt(position(env.state.doc, 'tail')));
    const bookmarked = sel.getBookmark().map(mapping).resolve(env.state.doc);
    assert.ok(!(bookmarked instanceof SiblingSelection));
    assert.ok(bookmarked instanceof TextSelection);
  }

  // (i) Standalone bookmark map/resolve through a real transaction mapping,
  //     resolved against the resulting document (no state.apply of the
  //     bookmarked selection involved).
  {
    const doc = fixture();
    const sel = SiblingSelection.create(doc, c0, b0);
    const bookmark = sel.getBookmark();
    const env = createEnv();
    const mutation = env.state.tr.insert(position(env.state.doc, 'bravo'),
      paragraph('bookmark-only', 'bookmark-only'));
    const mapping = mutation.mapping;
    env.dispatch(mutation);
    const resolved = bookmark.map(mapping).resolve(env.state.doc);
    assert.ok(resolved instanceof SiblingSelection);
    const expected = SiblingSelection.create(env.state.doc,
      position(env.state.doc, 'charlie'), position(env.state.doc, 'bravo'));
    assert.ok(resolved.eq(expected));
  }

  process.stdout.write('SIBLING_MAPPING_OK\n');
});

// ---------------------------------------------------------------------------
// Group 3: replaceSiblingBlocks contract and history integration
// ---------------------------------------------------------------------------

test('SIBLING_HISTORY: replacement contract, fill, isolation and undo/redo', () => {
  // --- Basic reverse two-block replacement on the example document -------
  {
    const env = createEnv();
    const s0 = env.state;
    const b = position(s0.doc, 'bravo');
    const c = position(s0.doc, 'charlie');
    const sel = SiblingSelection.create(s0.doc, c, b);
    env.dispatch(s0.tr.setSelection(sel));
    let dispatches = 0;
    const countingDispatch = tr => { dispatches++; env.dispatch(tr); };
    const replacement = closedBlockSlice([paragraph('first', 'r1'), paragraph('second', 'r2')]);
    const ok = replaceSiblingBlocks(env.state, replacement, countingDispatch);
    assert.equal(ok, true);
    assert.equal(dispatches, 1, 'exactly one transaction dispatched');
    const state = env.state;
    assert.ok(state.selection instanceof TextSelection, 'post-replace selection is a normal cursor');
    assert.equal(state.selection.empty, true);
    // Cursor sits at the end of the last inserted block's text.
    const r2 = state.doc.nodeAt(position(state.doc, 'r2'));
    const expectedCursor = position(state.doc, 'r2') + 1 + r2.textContent.length;
    assert.equal(state.selection.head, expectedCursor);
    // Only the selected range changed; parent and neighbours survive.
    const inner = state.doc.nodeAt(position(state.doc, 'inner'));
    assert.equal(inner.childCount, 3);
    assert.deepEqual(inner.content.toJSON().map(n => n.attrs.id), ['alpha', 'r1', 'r2']);
    assert.equal(state.doc.nodeAt(position(state.doc, 'alpha')).textContent, 'alpha');
    assert.equal(state.doc.nodeAt(position(state.doc, 'south')).textContent, 'south');
    assert.equal(state.doc.nodeAt(position(state.doc, 'tail')).textContent, 'tail');
    assert.equal(state.doc.nodeAt(position(state.doc, 'outer')).attrs.id, 'outer');
  }

  // --- Command only handles SiblingSelection -------------------------------
  {
    const env = createEnv();
    const textState = env.state; // default selection is a text cursor
    assert.ok(textState.selection instanceof TextSelection);
    let called = 0;
    const spy = () => { called++; };
    assert.equal(replaceSiblingBlocks(textState, closedBlockSlice([paragraph('x')]), spy), false);
    assert.equal(called, 0);

    const nodeEnv = createEnv();
    const innerPos = position(nodeEnv.state.doc, 'inner');
    nodeEnv.dispatch(nodeEnv.state.tr.setSelection(NodeSelection.create(nodeEnv.state.doc, innerPos)));
    assert.ok(nodeEnv.state.selection instanceof NodeSelection);
    assert.equal(replaceSiblingBlocks(nodeEnv.state, closedBlockSlice([paragraph('x')]), spy), false);
    assert.equal(called, 0);
  }

  // --- Invalid slices: false, no transaction, state untouched --------------
  {
    const env = createEnv();
    const s0 = env.state;
    env.dispatch(s0.tr.setSelection(SiblingSelection.create(
      s0.doc, position(s0.doc, 'charlie'), position(s0.doc, 'bravo'))));
    const docBefore = env.state.doc.toJSON();
    const depthBefore = undoDepth(env.state);
    let dispatches = 0;
    const spy = () => { dispatches++; };

    assert.equal(replaceSiblingBlocks(env.state, null, spy), false);
    assert.equal(replaceSiblingBlocks(env.state, {content: null}, spy), false);
    assert.equal(replaceSiblingBlocks(env.state, new Slice(Fragment.from(paragraph('open')), 1, 0), spy), false,
      'open slice rejected');
    assert.equal(replaceSiblingBlocks(env.state, new Slice(Fragment.from(schema.text('inline')), 0, 0), spy), false,
      'inline content rejected');
    assert.equal(dispatches, 0, 'no transaction for invalid input');
    assert.deepEqual(env.state.doc.toJSON(), docBefore);
    assert.equal(undoDepth(env.state), depthBefore);
    assert.ok(env.state.selection instanceof SiblingSelection);

    // Content that violates the current parent's content rule is rejected.
    const strictSchema = new Schema({nodes: {
      doc: {content: 'container+'},
      container: {group: 'block', content: 'paragraph+', attrs: {id: {default: null}}},
      paragraph: {group: 'block', content: 'text*', attrs: {id: {default: null}}},
      text: {group: 'inline'}
    }});
    const strictDoc = strictSchema.nodeFromJSON({type: 'doc', content: [{
      type: 'container', attrs: {id: 'box'}, content: [
        {type: 'paragraph', attrs: {id: 'pa'}, content: [{type: 'text', text: 'a'}]},
        {type: 'paragraph', attrs: {id: 'pb'}, content: [{type: 'text', text: 'b'}]}
      ]
    }]});
    let strictState = EditorState.create({doc: strictDoc, plugins: [history()]});
    const pa = (() => { let p; strictDoc.descendants((n, pos) => { if (n.attrs.id === 'pa') p = pos; }); return p; })();
    const pb = (() => { let p; strictDoc.descendants((n, pos) => { if (n.attrs.id === 'pb') p = pos; }); return p; })();
    strictState = strictState.apply(strictState.tr.setSelection(SiblingSelection.create(strictState.doc, pb, pa)));
    const containerNode = strictState.doc.nodeAt((() => {
      let p; strictState.doc.descendants((n, pos) => { if (n.attrs.id === 'box') p = pos; }); return p;
    })());
    assert.ok(containerNode);
    const violating = closedBlockSlice([strictSchema.nodes.container.create({id: 'intruder'})]);
    let strictDispatches = 0;
    const strictDispatch = tr => { strictDispatches++; strictState = strictState.apply(tr); };
    assert.equal(replaceSiblingBlocks(strictState, violating, strictDispatch), false,
      'block type not allowed by parent rule rejected');
    assert.equal(strictDispatches, 0);
    assert.ok(strictState.selection instanceof SiblingSelection);
  }

  // --- Query mode (no dispatch): validate only, no state/history change ----
  {
    const env = createEnv();
    const s0 = env.state;
    env.dispatch(s0.tr.setSelection(SiblingSelection.create(
      s0.doc, position(s0.doc, 'charlie'), position(s0.doc, 'bravo'))));
    const docJSON = env.state.doc.toJSON();
    const sel = env.state.selection;
    const valid = closedBlockSlice([paragraph('query-ok', 'q1')]);
    assert.equal(replaceSiblingBlocks(env.state, valid), true, 'query reports executable');
    assert.deepEqual(env.state.doc.toJSON(), docJSON, 'query does not change doc');
    assert.equal(env.state.selection, sel, 'query does not change selection');
    assert.equal(undoDepth(env.state), 0, 'query does not add history');
    assert.equal(replaceSiblingBlocks(env.state, new Slice(Fragment.from(schema.text('x')), 0, 0)), false);
    assert.equal(undoDepth(env.state), 0);
  }

  // --- Deletion without emptying the parent: remaining siblings stay -------
  {
    const env = createEnv();
    const s0 = env.state;
    env.dispatch(s0.tr.setSelection(SiblingSelection.create(
      s0.doc, position(s0.doc, 'charlie'), position(s0.doc, 'bravo'))));
    assert.equal(replaceSiblingBlocks(env.state, Slice.empty, env.dispatch), true);
    const inner = env.state.doc.nodeAt(position(env.state.doc, 'inner'));
    assert.equal(inner.childCount, 1, 'alpha survives as the only inner child');
    assert.equal(inner.firstChild.attrs.id, 'alpha');
    assert.ok(env.state.selection instanceof TextSelection);
  }

  // --- Deleting all inner children refills the quote with an empty paragraph
  {
    const env = createEnv();
    const s0 = env.state;
    const a = position(s0.doc, 'alpha');
    const c = position(s0.doc, 'charlie');
    env.dispatch(s0.tr.setSelection(SiblingSelection.create(s0.doc, c, a))); // all three inner blocks, reversed
    assert.equal(replaceSiblingBlocks(env.state, Slice.empty, env.dispatch), true);
    const innerPos = position(env.state.doc, 'inner');
    const inner = env.state.doc.nodeAt(innerPos);
    assert.ok(inner, 'the blockquote container is retained');
    assert.equal(inner.type.name, 'blockquote');
    assert.equal(inner.childCount, 1, 'minimal legal content inserted');
    assert.equal(inner.firstChild.type.name, 'paragraph');
    assert.equal(inner.firstChild.textContent, '');
    assert.ok(env.state.selection instanceof TextSelection);
    const cursor = env.state.selection.head;
    assert.ok(cursor >= innerPos + 1 && cursor <= innerPos + 2, 'cursor inside the empty paragraph');
    env.state.doc.check();
  }

  // --- Deleting all top-level blocks refills the doc root ------------------
  {
    const env = createEnv();
    const s0 = env.state;
    env.dispatch(s0.tr.setSelection(SiblingSelection.create(
      s0.doc, position(s0.doc, 'tail'), position(s0.doc, 'outer')))); // outer..tail reversed
    assert.equal(replaceSiblingBlocks(env.state, Slice.empty, env.dispatch), true);
    assert.equal(env.state.doc.childCount, 1);
    assert.equal(env.state.doc.firstChild.type.name, 'paragraph');
    assert.equal(env.state.doc.firstChild.textContent, '');
    env.state.doc.check();
  }

  // --- One replacement = one isolated undo step amid adjacent typing ------
  {
    const env = createEnv();
    let state = env.state;
    // Normal input immediately before the block replacement.
    const alphaPos = position(state.doc, 'alpha');
    env.dispatch(state.tr.insertText('X', alphaPos + 1).setTime(1000));
    state = env.state;
    assert.equal(undoDepth(state), 1, 'normal typing is one history event');

    const b2 = position(state.doc, 'bravo');
    const c2 = position(state.doc, 'charlie');
    const sibling = SiblingSelection.create(state.doc, c2, b2);
    env.dispatch(state.tr.setSelection(sibling));
    assert.equal(undoDepth(env.state), 1, 'setting a selection adds no undo step');

    const docBeforeReplace = env.state.doc;
    const replacement = closedBlockSlice([paragraph('first', 'r1'), paragraph('second', 'r2')]);
    assert.equal(replaceSiblingBlocks(env.state, replacement, env.dispatch), true);
    state = env.state;
    assert.equal(undoDepth(state), 2, 'replacement is its own undo event');
    assert.ok(state.selection instanceof TextSelection);
    const postReplaceCursor = state.selection.head;

    // Fence the following adjacent normal input, exactly as the replay does.
    env.dispatch(closeHistory(env.state.tr));
    env.dispatch(env.state.tr.insertText('!', env.state.selection.head).setTime(1002));
    state = env.state;
    assert.equal(undoDepth(state), 3, 'trailing typing is a separate event');
    assert.equal(redoDepth(state), 0);

    // Undo the trailing typing only.
    assert.equal(undo(state, env.dispatch), true);
    state = env.state;
    assert.ok(state.doc.nodeAt(position(state.doc, 'r2')), 'replacement survives typing undo');
    assert.equal(state.doc.nodeAt(position(state.doc, 'r2')).textContent, 'second');
    assert.equal(undoDepth(state), 2);
    assert.equal(redoDepth(state), 1);

    // Undo the block replacement: original document AND SiblingSelection with
    // its kind, full range and direction are restored.
    assert.equal(undo(state, env.dispatch), true);
    state = env.state;
    assert.ok(state.doc.eq(docBeforeReplace), 'original document restored');
    assert.ok(state.selection instanceof SiblingSelection, 'SiblingSelection kind restored');
    assert.ok(state.selection.eq(sibling), 'full range and direction restored');
    assert.equal(state.selection.toJSON().type, 'siblingBlocks');
    assert.equal(state.selection.anchor, c2 + state.doc.nodeAt(c2).nodeSize);
    assert.equal(state.selection.head, b2);
    assert.equal(undoDepth(state), 1);
    assert.equal(redoDepth(state), 2);

    // Redo the replacement: result document and the post-replace normal cursor.
    assert.equal(redo(state, env.dispatch), true);
    state = env.state;
    assert.ok(state.doc.nodeAt(position(state.doc, 'r2')), 'replacement redone');
    assert.equal(state.doc.nodeAt(position(state.doc, 'r2')).textContent, 'second');
    assert.ok(state.selection instanceof TextSelection, 'normal cursor redone');
    assert.equal(state.selection.head, postReplaceCursor);

    // Redo the trailing typing as well: continuous undo/redo chain.
    assert.equal(redo(state, env.dispatch), true);
    state = env.state;
    assert.equal(state.doc.nodeAt(position(state.doc, 'r2')).textContent, 'second!');
    assert.equal(undoDepth(state), 3);
  }

  // --- addToHistory=false prefix insertion after replacement ---------------
  {
    const env = createEnv();
    let state = env.state;
    const b = position(state.doc, 'bravo');
    const c = position(state.doc, 'charlie');
    env.dispatch(state.tr.setSelection(SiblingSelection.create(state.doc, c, b)));
    const replacement = closedBlockSlice([paragraph('replaced', 'new')]);
    assert.equal(replaceSiblingBlocks(env.state, replacement, env.dispatch), true);
    state = env.state;
    const cursorAfterReplace = state.selection.head;
    const prefixNode = paragraph('prefix', 'prefix');
    const prefixSize = prefixNode.nodeSize;

    // Non-history prefix insertion (collaboration-style) right after replace.
    env.dispatch(env.state.tr.insert(0, prefixNode).setMeta('addToHistory', false));
    state = env.state;
    assert.equal(state.doc.child(0).attrs.id, 'prefix');
    assert.equal(undoDepth(state), 1, 'prefix is not an undoable event');

    assert.equal(undo(state, env.dispatch), true);
    state = env.state;
    assert.equal(state.doc.child(0).attrs.id, 'prefix', 'prefix survives undo');
    assert.ok(state.selection instanceof SiblingSelection, 'block selection restored across prefix');
    const bP = position(state.doc, 'bravo');
    const cP = position(state.doc, 'charlie');
    assert.equal(bP, b + prefixSize, 'range translated by prefix');
    assert.equal(cP, c + prefixSize);
    assert.equal(state.selection.from, bP);
    assert.equal(state.selection.to, cP + state.doc.nodeAt(cP).nodeSize);
    assert.equal(state.selection.anchor, state.selection.to, 'direction still reverse');
    assert.equal(state.selection.head, bP);

    assert.equal(redo(state, env.dispatch), true);
    state = env.state;
    assert.equal(state.doc.child(0).attrs.id, 'prefix', 'prefix survives redo');
    assert.equal(state.doc.nodeAt(position(state.doc, 'new')).textContent, 'replaced');
    assert.ok(state.selection instanceof TextSelection);
    assert.equal(state.selection.head, cursorAfterReplace + prefixSize,
      'redo cursor follows the prefix shift');
  }

  process.stdout.write('SIBLING_HISTORY_OK\n');
});
