// Headless replay for the block-level SiblingSelection feature.
//
// Run with:  node examples/sibling-replay.mjs
//
// It drives the real bundled ProseMirror EditorState / Transaction / history
// modules through the nested fixture (fixtures/nested.json):
//   1. the headline reverse drag: charlie (anchor) -> bravo (head) covers
//      bravo + charlie as one block range inside the inner blockquote;
//   2. block-aware mapping through boundary and internal insertions, plus a
//      standalone bookmark map/resolve;
//   3. replaceSiblingBlocks replacing the reverse-selected pair with two new
//      blocks, fenced as one history step next to adjacent typing, with
//      undo restoring the SiblingSelection and redo restoring the cursor;
//   4. an addToHistory=false prefix insertion that survives undo/redo and
//      carries the selection positions along.

import {Slice, Fragment} from 'prosemirror-model';
import {EditorState, Selection} from 'prosemirror-state';
import {history, undo, redo, undoDepth, closeHistory} from 'prosemirror-history';
import {fixture, position, paragraph} from '../task_support/fixture.mjs';
import {SiblingSelection, replaceSiblingBlocks} from '../app/sibling-selection.mjs';

function env() {
  let state = EditorState.create({doc: fixture(), plugins: [history()]});
  const dispatch = tr => {
    state = state.apply(tr);
    state.doc.check();
    return tr;
  };
  return {get state() { return state; }, dispatch};
}

function idsOf(sel) {
  const slice = sel.content();
  return Array.from({length: slice.content.childCount},
    (_, i) => slice.content.child(i).attrs.id);
}

console.log('== 1. reverse sibling selection: charlie anchor, bravo head ==');
{
  const {state} = env();
  const b = position(state.doc, 'bravo');
  const c = position(state.doc, 'charlie');
  const sel = SiblingSelection.create(state.doc, c, b);
  console.log('json      ', JSON.stringify(sel.toJSON()));
  console.log('from/to   ', sel.from, sel.to, '(input block positions were', b, c, ')');
  console.log('anchor/head', sel.anchor, sel.head, '-> reverse direction');
  console.log('covered   ', idsOf(sel));
  console.log('closed slice open sides:', sel.content().openStart, sel.content().openEnd);
}

console.log('== 2. structural mapping ==');
{
  // Internal insertion between bravo and charlie is absorbed.
  const internal = env();
  const s0 = internal.state;
  internal.dispatch(s0.tr.setSelection(
    SiblingSelection.create(s0.doc, position(s0.doc, 'charlie'), position(s0.doc, 'bravo'))));
  const sel = internal.state.selection;
  internal.dispatch(internal.state.tr.insert(position(internal.state.doc, 'charlie'),
    paragraph('inserted-inside', 'inserted-inside')));
  console.log('internal insert ->', idsOf(internal.state.selection));

  // Boundary insertion at the left edge stays outside the range.
  const edge = env();
  const e0 = edge.state;
  edge.dispatch(e0.tr.setSelection(
    SiblingSelection.create(e0.doc, position(e0.doc, 'charlie'), position(e0.doc, 'bravo'))));
  const edgeSel = edge.state.selection;
  edge.dispatch(edge.state.tr.insert(edgeSel.from, paragraph('inserted-edge', 'inserted-edge')));
  console.log('boundary insert ->', idsOf(edge.state.selection),
    'type', edge.state.selection.toJSON().type);

  // Standalone bookmark mapping (no state.apply of the selection).
  const bookmarkEnv = env();
  const doc = fixture();
  const bookmark = SiblingSelection.create(doc, position(doc, 'charlie'), position(doc, 'bravo')).getBookmark();
  const mutation = bookmarkEnv.state.tr.insert(position(bookmarkEnv.state.doc, 'charlie'),
    paragraph('bookmark-moved', 'bookmark-moved'));
  bookmarkEnv.dispatch(mutation);
  const resolved = bookmark.map(mutation.mapping).resolve(bookmarkEnv.state.doc);
  console.log('bookmark  ->', resolved.constructor.name, JSON.stringify(resolved.toJSON()),
    idsOf(resolved));
}

console.log('== 3. reverse two-block replacement + isolated history ==');
{
  const editor = env();
  let state = editor.state;
  // Adjacent normal input before the replacement (timestamps close to the
  // replacement's wall-clock time in a real run).
  editor.dispatch(state.tr.insertText('X', position(state.doc, 'alpha') + 1).setTime(1000));
  state = editor.state;

  const b = position(state.doc, 'bravo');
  const c = position(state.doc, 'charlie');
  const sibling = SiblingSelection.create(state.doc, c, b);
  editor.dispatch(state.tr.setSelection(sibling));
  console.log('undoDepth after selection-only set:', undoDepth(editor.state), '(expected 1 from typing)');

  const replacement = new Slice(Fragment.from([
    paragraph('one', 'replaced-one'),
    paragraph('two', 'replaced-two')
  ]), 0, 0);
  const docBeforeReplace = editor.state.doc;
  const applied = replaceSiblingBlocks(editor.state, replacement, editor.dispatch);
  state = editor.state;
  console.log('replace   ->', applied, '| selection', state.selection.constructor.name,
    'cursor', state.selection.head, '| undoDepth', undoDepth(state));
  console.log('inner ids ', state.doc.nodeAt(position(state.doc, 'inner'))
    .content.toJSON().map(n => n.attrs.id));

  // Fence the following adjacent typing so it starts its own history event,
  // mirroring task_support/baseline.mjs.
  editor.dispatch(closeHistory(editor.state.tr));
  editor.dispatch(editor.state.tr.insertText('!', editor.state.selection.head).setTime(1002));
  console.log('after adjacent typing, undoDepth:', undoDepth(editor.state), '(expected 3)');

  undo(editor.state, editor.dispatch); // remove the trailing '!'
  undo(editor.state, editor.dispatch); // undo the block replacement
  state = editor.state;
  console.log('undo x2   -> selection', state.selection.constructor.name,
    JSON.stringify(state.selection.toJSON()), 'direction',
    state.selection.anchor > state.selection.head ? 'reverse' : 'forward');
  console.log('restored  ', idsOf(state.selection),
    '| doc equals pre-replace:', state.doc.eq(docBeforeReplace));

  redo(editor.state, editor.dispatch); // redo the replacement
  state = editor.state;
  console.log('redo      -> selection', state.selection.constructor.name,
    'cursor', state.selection.head,
    '| inner ids', state.doc.nodeAt(position(state.doc, 'inner'))
      .content.toJSON().map(n => n.attrs.id));
}

console.log('== 4. non-history prefix insertion around undo/redo ==');
{
  const editor = env();
  let state = editor.state;
  editor.dispatch(state.tr.setSelection(
    SiblingSelection.create(state.doc, position(state.doc, 'charlie'), position(state.doc, 'bravo'))));
  replaceSiblingBlocks(editor.state,
    new Slice(Fragment.from(paragraph('replaced', 'replaced')), 0, 0), editor.dispatch);
  state = editor.state;
  const cursorWithoutPrefix = state.selection.head;

  editor.dispatch(editor.state.tr
    .insert(0, paragraph('prefix', 'prefix'))
    .setMeta('addToHistory', false));
  state = editor.state;
  console.log('prefix    -> doc child 0:', state.doc.child(0).attrs.id,
    '| undoDepth', undoDepth(state), '(prefix is not undoable)');

  undo(editor.state, editor.dispatch);
  state = editor.state;
  console.log('undo      -> prefix kept:', state.doc.child(0).attrs.id === 'prefix',
    '| selection', state.selection.constructor.name,
    JSON.stringify(state.selection.toJSON()),
    '| range', state.selection.from, state.selection.to);

  redo(editor.state, editor.dispatch);
  state = editor.state;
  console.log('redo      -> prefix kept:', state.doc.child(0).attrs.id === 'prefix',
    '| replacement:', state.doc.nodeAt(position(state.doc, 'replaced')).textContent,
    '| cursor', state.selection.head, '(without prefix', cursorWithoutPrefix, '+ 8)');
}

console.log('SIBLING_REPLAY_OK');
