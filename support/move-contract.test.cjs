const {test} = require('node:test');
const assert = require('node:assert/strict');
const {L, H, createHeadlessEditor} = require('./runtime.cjs');
const {
  $getRoot,
  $createParagraphNode,
  $createTextNode,
  $getNodeByKey,
  $getSelection,
  $createRangeSelection,
  $setSelection,
  UNDO_COMMAND,
  REDO_COMMAND,
} = L;

const tick = () => new Promise((resolve) => setImmediate(resolve));

// Builds:
//   paragraph A: [ bold "AA"(x), italic "BB"(y) ]
//   paragraph B: [ code "CC"(z) ]
// and returns the stable keys so assertions can name nodes instead of quoting
// generated keys.
function makeEditor() {
  const editor = createHeadlessEditor({namespace: 'move-contract', onError: (e) => {
    throw e;
  }});
  const keys = {};
  editor.update(
    () => {
      const a = $createParagraphNode();
      const b = $createParagraphNode();
      const x = $createTextNode('AA').toggleFormat('bold');
      const y = $createTextNode('BB').toggleFormat('italic');
      const z = $createTextNode('CC').toggleFormat('code');
      a.append(x, y);
      b.append(z);
      $getRoot().append(a, b);
      Object.assign(keys, {
        a: a.getKey(),
        b: b.getKey(),
        x: x.getKey(),
        y: y.getKey(),
        z: z.getKey(),
      });
    },
    {discrete: true},
  );
  return {editor, keys};
}

function pointSpec(keys, key, offset, type) {
  return {key, offset, type};
}

function setSelection(editor, keys, anchor, focus) {
  editor.update(
    () => {
      const selection = $createRangeSelection();
      selection.anchor.set(anchor.key, anchor.offset, anchor.type);
      selection.focus.set(focus.key, focus.offset, focus.type);
      $setSelection(selection);
    },
    {discrete: true},
  );
}

// Captures concrete child order (by node key), text, text format and both
// selection endpoints. Keys are translated back to their fixture aliases so
// the expected values stay readable and identity preservation is checked.
function snapshot(editor, keys) {
  return editor.getEditorState().read(() => {
    const alias = new Map();
    for (const [name, key] of Object.entries(keys)) {
      alias.set(key, name);
    }
    const label = (key) => alias.get(key) ?? key;
    const point = (p) => ({key: label(p.key), offset: p.offset, type: p.type});
    const paragraphs = $getRoot().getChildren();
    const selection = $getSelection();
    return {
      order: paragraphs.map((paragraph) =>
        paragraph.getChildrenKeys().map((key) => label(key)),
      ),
      text: paragraphs.map((paragraph) =>
        paragraph.getChildren().map((node) => node.getTextContent()),
      ),
      format: paragraphs.map((paragraph) =>
        paragraph.getChildren().map((node) => node.getFormat()),
      ),
      anchor: point(selection.anchor),
      focus: point(selection.focus),
    };
  });
}

const elementPoint = (key, offset) => pointSpec(null, key, offset, 'element');
const textPoint = (key, offset) => pointSpec(null, key, offset, 'text');
const collapsed = (point) => [point, point];

function move(name, fn) {
  return {name, fn};
}

// --- The headline scenario: bold AA + italic BB, then CC; move AA before CC.
test('element point directly behind the moved child follows it (AA before CC)', () => {
  const {editor, keys} = makeEditor();
  // Collapsed element endpoint sitting directly behind AA (paragraph A, off 1).
  setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 1)));
  editor.update(
    () => $getNodeByKey(keys.z).insertBefore($getNodeByKey(keys.x)),
    {discrete: true},
  );
  assert.deepEqual(snapshot(editor, keys), {
    order: [['y'], ['x', 'z']],
    text: [['BB'], ['AA', 'CC']],
    format: [[2], [1, 16]],
    // The endpoint follows AA into paragraph B (offset 1, right behind AA),
    // it must not stay behind BB.
    anchor: {key: 'b', offset: 1, type: 'element'},
    focus: {key: 'b', offset: 1, type: 'element'},
  });
});

// --- The three entry points obey the same rules for an equivalent move.
test('insertBefore / insertAfter / splice produce equivalent moves and endpoints', () => {
  // "AA before CC": insertBefore and a start-of-parent splice are equivalent.
  const beforeCC = [
    move('insertBefore', (k) =>
      $getNodeByKey(k.z).insertBefore($getNodeByKey(k.x)),
    ),
    move('splice(0)', (k) =>
      $getNodeByKey(k.b).splice(0, 0, [$getNodeByKey(k.x)]),
    ),
  ];
  const expectedBeforeCC = {
    order: [['y'], ['x', 'z']],
    text: [['BB'], ['AA', 'CC']],
    format: [[2], [1, 16]],
    anchor: {key: 'b', offset: 1, type: 'element'},
    focus: {key: 'b', offset: 1, type: 'element'},
  };
  for (const entry of beforeCC) {
    const {editor, keys} = makeEditor();
    setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 1)));
    editor.update(() => entry.fn(keys), {discrete: true});
    assert.deepEqual(
      snapshot(editor, keys),
      expectedBeforeCC,
      `entry ${entry.name} should match the shared move contract`,
    );
  }

  // "AA after CC": insertAfter and an index-1 splice are equivalent.
  const afterCC = [
    move('insertAfter', (k) =>
      $getNodeByKey(k.z).insertAfter($getNodeByKey(k.x)),
    ),
    move('splice(1)', (k) =>
      $getNodeByKey(k.b).splice(1, 0, [$getNodeByKey(k.x)]),
    ),
  ];
  const expectedAfterCC = {
    order: [['y'], ['z', 'x']],
    text: [['BB'], ['CC', 'AA']],
    format: [[2], [16, 1]],
    // The endpoint keeps following AA, now at the end of paragraph B.
    anchor: {key: 'b', offset: 2, type: 'element'},
    focus: {key: 'b', offset: 2, type: 'element'},
  };
  for (const entry of afterCC) {
    const {editor, keys} = makeEditor();
    setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 1)));
    editor.update(() => entry.fn(keys), {discrete: true});
    assert.deepEqual(
      snapshot(editor, keys),
      expectedAfterCC,
      `entry ${entry.name} should match the shared move contract`,
    );
  }
});

// --- Same-parent reordering, forward and backward.
test('same-parent move forward (AA after BB) keeps one offset accounting', () => {
  const expected = {
    order: [['y', 'x'], ['z']],
    text: [['BB', 'AA'], ['CC']],
    format: [[2, 1], [16]],
    // Endpoint used to sit behind AA (old offset 1); it follows AA forward.
    anchor: {key: 'a', offset: 2, type: 'element'},
    focus: {key: 'a', offset: 2, type: 'element'},
  };
  const entries = [
    move('insertAfter', (k) =>
      $getNodeByKey(k.y).insertAfter($getNodeByKey(k.x)),
    ),
    move('splice(2)', (k) =>
      $getNodeByKey(k.a).splice(2, 0, [$getNodeByKey(k.x)]),
    ),
  ];
  for (const entry of entries) {
    const {editor, keys} = makeEditor();
    setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 1)));
    editor.update(() => entry.fn(keys), {discrete: true});
    assert.deepEqual(snapshot(editor, keys), expected, entry.name);
  }
});

test('same-parent move backward (BB before AA)', () => {
  const expected = {
    order: [['y', 'x'], ['z']],
    text: [['BB', 'AA'], ['CC']],
    format: [[2, 1], [16]],
    // Endpoint used to sit behind BB (old offset 2); it follows BB backward.
    anchor: {key: 'a', offset: 1, type: 'element'},
    focus: {key: 'a', offset: 1, type: 'element'},
  };
  const entries = [
    move('insertBefore', (k) =>
      $getNodeByKey(k.x).insertBefore($getNodeByKey(k.y)),
    ),
    move('splice(0)', (k) =>
      $getNodeByKey(k.a).splice(0, 0, [$getNodeByKey(k.y)]),
    ),
  ];
  for (const entry of entries) {
    const {editor, keys} = makeEditor();
    setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 2)));
    editor.update(() => entry.fn(keys), {discrete: true});
    assert.deepEqual(snapshot(editor, keys), expected, entry.name);
  }
});

// --- One splice moving several already-attached nodes, in array order.
test('splice moves several sources together and preserves keys, text, format', () => {
  const {editor, keys} = makeEditor();
  setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 1)));
  editor.update(
    () =>
      $getNodeByKey(keys.b).splice(0, 0, [
        $getNodeByKey(keys.x),
        $getNodeByKey(keys.y),
      ]),
    {discrete: true},
  );
  assert.deepEqual(snapshot(editor, keys), {
    // Source paragraph is emptied; moved nodes keep array order and identity.
    order: [[], ['x', 'y', 'z']],
    text: [[], ['AA', 'BB', 'CC']],
    format: [[], [1, 2, 16]],
    // Endpoint behind AA follows AA; BB and CC are after it.
    anchor: {key: 'b', offset: 1, type: 'element'},
    focus: {key: 'b', offset: 1, type: 'element'},
  });
});

test('multi-source splice leaves an emptied source parent at offset 0', () => {
  const {editor, keys} = makeEditor();
  // An endpoint at the start of the source paragraph has no moved child after
  // it, so it stays on the now-empty parent at offset 0.
  setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 0)));
  editor.update(
    () =>
      $getNodeByKey(keys.b).splice(0, 0, [
        $getNodeByKey(keys.x),
        $getNodeByKey(keys.y),
      ]),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.order, [[], ['x', 'y', 'z']]);
  assert.deepEqual(state.anchor, {key: 'a', offset: 0, type: 'element'});
  assert.deepEqual(state.focus, {key: 'a', offset: 0, type: 'element'});
});

// --- Cross-paragraph backward range: anchor and focus are mapped separately.
test('backward range across paragraphs maps anchor and focus independently', () => {
  const {editor, keys} = makeEditor();
  // Backward selection: anchor is the later point (A offset 2), focus the
  // earlier one (A offset 1, directly behind the moved AA).
  setSelection(
    editor,
    keys,
    elementPoint(keys.a, 2),
    elementPoint(keys.a, 1),
  );
  editor.update(
    () => $getNodeByKey(keys.b).splice(0, 0, [$getNodeByKey(keys.x)]),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.order, [['y'], ['x', 'z']]);
  // The focus sat behind AA and follows it into paragraph B (offset 1)...
  assert.deepEqual(state.focus, {key: 'b', offset: 1, type: 'element'});
  // ...while the anchor stays in A, recomputed against the surviving BB.
  assert.deepEqual(state.anchor, {key: 'a', offset: 1, type: 'element'});
  assert.equal(state.anchor.key !== state.focus.key, true);
});

// --- Unmoved source endpoint and target insertion-opening endpoint.
test('unmoved source endpoint is not dragged along', () => {
  const {editor, keys} = makeEditor();
  // Endpoint behind BB (A offset 2): AA is the child at index 0, so this
  // endpoint is not directly behind the moved node and must stay in A.
  setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 2)));
  editor.update(
    () => $getNodeByKey(keys.b).splice(0, 0, [$getNodeByKey(keys.x)]),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.order, [['y'], ['x', 'z']]);
  assert.deepEqual(state.anchor, {key: 'a', offset: 1, type: 'element'});
  assert.deepEqual(state.focus, {key: 'a', offset: 1, type: 'element'});
});

test('endpoint on the target insertion opening uses right affinity', () => {
  const {editor, keys} = makeEditor();
  // Collapsed endpoint at the start of paragraph B, exactly the insertion slot.
  setSelection(editor, keys, ...collapsed(elementPoint(keys.b, 0)));
  editor.update(
    () => $getNodeByKey(keys.z).insertBefore($getNodeByKey(keys.x)),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.order, [['y'], ['x', 'z']]);
  // Right affinity: the point lands after the inserted AA, not before it.
  assert.deepEqual(state.anchor, {key: 'b', offset: 1, type: 'element'});
  assert.deepEqual(state.focus, {key: 'b', offset: 1, type: 'element'});
});

// --- Text endpoints travel with the node, keeping their UTF-16 offset.
test('text endpoint keeps its node key and UTF-16 offset across a move', () => {
  const {editor, keys} = makeEditor();
  setSelection(editor, keys, ...collapsed(textPoint(keys.x, 1)));
  editor.update(
    () => $getNodeByKey(keys.z).insertBefore($getNodeByKey(keys.x)),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.order, [['y'], ['x', 'z']]);
  assert.deepEqual(state.anchor, {key: 'x', offset: 1, type: 'text'});
  assert.deepEqual(state.focus, {key: 'x', offset: 1, type: 'text'});
});

test('UTF-16 offset inside a surrogate pair survives a move', () => {
  const editor = createHeadlessEditor({
    namespace: 'move-unicode',
    onError: (e) => {
      throw e;
    },
  });
  const u = {};
  editor.update(
    () => {
      const p = $createParagraphNode();
      const q = $createParagraphNode();
      // "A" + surrogate pair + "B" -> UTF-16 length 4; offset 2 is inside emoji.
      const t = $createTextNode('A\u{1F600}B');
      // A differently formatted neighbor keeps the two TextNodes from being
      // merged by Lexical's standard same-format text normalization, so the
      // assertion isolates the move itself.
      const c = $createTextNode('C').toggleFormat('code');
      p.append(t);
      q.append(c);
      $getRoot().append(p, q);
      Object.assign(u, {p: p.getKey(), q: q.getKey(), t: t.getKey(), c: c.getKey()});
      t.select(2, 2);
    },
    {discrete: true},
  );
  editor.update(
    () => $getNodeByKey(u.c).insertBefore($getNodeByKey(u.t)),
    {discrete: true},
  );
  editor.getEditorState().read(() => {
    const selection = $getSelection();
    assert.equal(selection.anchor.key, u.t);
    assert.equal(selection.anchor.offset, 2);
    assert.equal(selection.anchor.type, 'text');
    assert.equal($getNodeByKey(u.t).getTextContent(), 'A\u{1F600}B');
  });
});

// --- restoreSelection=false keeps its original meaning (no remap).
test('insertBefore(restoreSelection=false) leaves the selection untouched', () => {
  const {editor, keys} = makeEditor();
  setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 1)));
  editor.update(
    () =>
      $getNodeByKey(keys.z).insertBefore($getNodeByKey(keys.x), false),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  // The tree still moves...
  assert.deepEqual(state.order, [['y'], ['x', 'z']]);
  // ...but the selection endpoint is intentionally not restored/remapped.
  assert.deepEqual(state.anchor, {key: 'a', offset: 1, type: 'element'});
  assert.deepEqual(state.focus, {key: 'a', offset: 1, type: 'element'});
});

// --- Moving a block keeps descendant keys, text and inner endpoints.
test('block move preserves descendants and the endpoints inside them', () => {
  const {editor, keys} = makeEditor();
  setSelection(
    editor,
    keys,
    elementPoint(keys.a, 1),
    textPoint(keys.x, 1),
  );
  // Swap the two top-level paragraphs by moving paragraph A after B.
  editor.update(
    () => $getNodeByKey(keys.b).insertAfter($getNodeByKey(keys.a)),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.order, [['z'], ['x', 'y']]);
  assert.deepEqual(state.text, [['CC'], ['AA', 'BB']]);
  assert.deepEqual(state.format, [[16], [1, 2]]);
  // Both endpoints reference keys that live inside the moved paragraph and
  // survive with the same offsets.
  assert.deepEqual(state.anchor, {key: 'a', offset: 1, type: 'element'});
  assert.deepEqual(state.focus, {key: 'x', offset: 1, type: 'text'});
});

// --- Boundary offsets across a larger same-parent reorder stay monotonic.
function makeRowEditor() {
  const editor = createHeadlessEditor({
    namespace: 'move-row',
    onError: (e) => {
      throw e;
    },
  });
  const keys = {};
  editor.update(
    () => {
      const p = $createParagraphNode();
      const formats = ['bold', 'italic', 'underline', 'code'];
      const nodes = [];
      for (let i = 0; i < 4; i++) {
        const node = $createTextNode(`N${i}`).toggleFormat(formats[i]);
        p.append(node);
        nodes.push(node);
      }
      $getRoot().append(p);
      Object.assign(keys, {p: p.getKey()});
      nodes.forEach((node, i) => {
        keys[`n${i}`] = node.getKey();
      });
    },
    {discrete: true},
  );
  return {editor, keys};
}

test('same-parent move to the end maps every boundary without overshoot', () => {
  // [n0 n1 n2 n3], move n1 to the end -> [n0 n2 n3 n1].
  const expectedByOffset = [0, 1, 4, 2, 4];
  for (let offset = 0; offset <= 4; offset++) {
    const {editor, keys} = makeRowEditor();
    setSelection(editor, keys, ...collapsed(elementPoint(keys.p, offset)));
    editor.update(
      () =>
        $getNodeByKey(keys.p).splice(4, 0, [$getNodeByKey(keys.n1)]),
      {discrete: true},
    );
    const state = snapshot(editor, keys);
    assert.deepEqual(state.order, [['n0', 'n2', 'n3', 'n1']]);
    assert.deepEqual(state.anchor, {
      key: 'p',
      offset: expectedByOffset[offset],
      type: 'element',
    });
  }
});

test('same-parent move to the front uses right affinity at the opening', () => {
  // [n0 n1 n2 n3], move n3 to the front -> [n3 n0 n1 n2].
  const expectedByOffset = [1, 2, 3, 4, 1];
  for (let offset = 0; offset <= 4; offset++) {
    const {editor, keys} = makeRowEditor();
    setSelection(editor, keys, ...collapsed(elementPoint(keys.p, offset)));
    editor.update(
      () => $getNodeByKey(keys.p).splice(0, 0, [$getNodeByKey(keys.n3)]),
      {discrete: true},
    );
    const state = snapshot(editor, keys);
    assert.deepEqual(state.order, [['n3', 'n0', 'n1', 'n2']]);
    assert.deepEqual(state.anchor, {
      key: 'p',
      offset: expectedByOffset[offset],
      type: 'element',
    });
  }
});

// --- Inserting a brand-new node keeps the legacy selection behavior.
test('inserting a brand-new node keeps the legacy insertion adjustment', () => {
  const {editor, keys} = makeEditor();
  setSelection(editor, keys, ...collapsed(elementPoint(keys.b, 0)));
  editor.update(
    () => $getNodeByKey(keys.z).insertBefore($createTextNode('DD')),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.text, [['AA', 'BB'], ['DD', 'CC']]);
  // Legacy behavior resolves the boundary element point onto the new text node.
  assert.equal(state.anchor.type, 'text');
  assert.equal(state.focus.type, 'text');
});

// --- Ordinary deletion keeps its legacy selection behavior.
test('ordinary deletion still moves a text endpoint onto a sibling', () => {
  const {editor, keys} = makeEditor();
  setSelection(editor, keys, ...collapsed(textPoint(keys.x, 1)));
  editor.update(
    () => $getNodeByKey(keys.a).splice(0, 1, []),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.order, [['y'], ['z']]);
  assert.deepEqual(state.anchor, {key: 'y', offset: 0, type: 'text'});
  assert.deepEqual(state.focus, {key: 'y', offset: 0, type: 'text'});
});

// --- A splice that mixes a move with a deletion uses one offset accounting.
test('mixed move-plus-delete splice does not double count the boundary', () => {
  const {editor, keys} = makeEditor();
  // Endpoint behind BB (A offset 2); delete AA (index 0) and move CC to the
  // same opening in one splice on paragraph A.
  setSelection(editor, keys, ...collapsed(elementPoint(keys.a, 2)));
  editor.update(
    () =>
      $getNodeByKey(keys.a).splice(0, 1, [$getNodeByKey(keys.z)]),
    {discrete: true},
  );
  const state = snapshot(editor, keys);
  assert.deepEqual(state.order, [['z', 'y'], []]);
  // The point stays on A, after both the inserted CC and surviving BB.
  assert.deepEqual(state.anchor, {key: 'a', offset: 2, type: 'element'});
  assert.deepEqual(state.focus, {key: 'a', offset: 2, type: 'element'});
});

// --- Sequential moves round-trip through the real history plugin.
test('undo/redo restores tree, keys and both endpoints across sequential moves', async () => {
  const {editor, keys} = makeEditor();
  const history = H.createEmptyHistoryState();
  const unregister = H.registerHistory(editor, history, 1000);

  // Record the fixture (with the endpoint we care about) as the base entry.
  editor.update(
    () => {
      setSelectionImmediate(keys, elementPoint(keys.a, 1));
      // Mark a leaf dirty so the update is pushed as its own history entry.
      $getNodeByKey(keys.y).getWritable();
    },
    {discrete: true, tag: 'history-push'},
  );
  const base = snapshot(editor, keys);

  editor.update(
    () => $getNodeByKey(keys.z).insertBefore($getNodeByKey(keys.x)),
    {discrete: true, tag: 'history-push'},
  );
  const afterFirst = snapshot(editor, keys);

  editor.update(
    () => $getNodeByKey(keys.y).insertAfter($getNodeByKey(keys.x)),
    {discrete: true, tag: 'history-push'},
  );
  const afterSecond = snapshot(editor, keys);

  assert.deepEqual(afterFirst.order, [['y'], ['x', 'z']]);
  assert.deepEqual(afterSecond.order, [['y', 'x'], ['z']]);

  assert.equal(editor.dispatchCommand(UNDO_COMMAND, undefined), true);
  await tick();
  assert.deepEqual(snapshot(editor, keys), afterFirst);

  assert.equal(editor.dispatchCommand(UNDO_COMMAND, undefined), true);
  await tick();
  assert.deepEqual(snapshot(editor, keys), base);

  assert.equal(editor.dispatchCommand(REDO_COMMAND, undefined), true);
  await tick();
  assert.deepEqual(snapshot(editor, keys), afterFirst);

  assert.equal(editor.dispatchCommand(REDO_COMMAND, undefined), true);
  await tick();
  assert.deepEqual(snapshot(editor, keys), afterSecond);

  unregister();
});

// Sets the active range selection from inside an update closure.
function setSelectionImmediate(keys, point) {
  const selection = $createRangeSelection();
  selection.anchor.set(point.key, point.offset, point.type);
  selection.focus.set(point.key, point.offset, point.type);
  $setSelection(selection);
}
