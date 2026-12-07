const {test} = require('node:test');
const assert = require('node:assert/strict');
const {makeTable, makeFakeDocument} = require('../fixtures/table.cjs');

const groupOptions = {
  columnResizeGroupMode: true,
  columnResizeMode: 'onEnd',
};

const startDrag = (table, header, event) => {
  const doc = makeFakeDocument();
  header.getResizeHandler(doc)(event);
  return doc;
};

const mouseEvent = (clientX) => ({type: 'mousedown', clientX, persist() {}});
const touchStart = (clientX) => ({
  type: 'touchstart',
  touches: [{clientX}],
  persist() {},
});
const touchMove = (clientX) => ({
  cancelable: true,
  preventDefault() {},
  stopPropagation() {},
  touches: [{clientX}],
});
const touchEnd = (clientX) => ({
  cancelable: true,
  preventDefault() {},
  stopPropagation() {},
  touches: [{clientX}],
});

const sizesOf = (table, ids) =>
  ids.map((id) => table.getColumn(id).getSize());

test('group drag from any of the three split segments uses every visible resizable leaf once', () => {
  for (const family of ['left', 'center', 'right']) {
    const table = makeTable(groupOptions);
    const segment = table[
      `get${family[0].toUpperCase()}${family.slice(1)}HeaderGroups`
    ]()[0].headers[0];
    assert.equal(segment.column.id, 'metrics');
    const doc = startDrag(table, segment, mouseEvent(0));
    doc.dispatch('mousemove', {clientX: 90});
    doc.dispatch('mouseup', {clientX: 90});

    // a is capped at 110, its remaining share flows to b and c (140 each).
    assert.deepEqual(sizesOf(table, ['a', 'b', 'c']), [110, 140, 140]);
    // Non-resizable and hidden leaves never move.
    assert.equal(table.getColumn('locked').getSize(), 80);
    assert.equal(table.getColumn('ghost').getIsVisible(), false);
    assert.equal(table.getColumn('ghost').getSize(), 60);

    // Partition widths and offsets across the three pinning areas.
    assert.equal(table.getLeftTotalSize(), 110);
    assert.equal(table.getCenterTotalSize(), 220);
    assert.equal(table.getRightTotalSize(), 140);
    assert.equal(table.getTotalSize(), 470);
    assert.equal(table.getColumn('a').getStart('left'), 0);
    assert.equal(table.getColumn('locked').getStart('center'), 0);
    assert.equal(table.getColumn('b').getStart('center'), 80);
    assert.equal(table.getColumn('c').getStart('right'), 0);
    assert.equal(table.getColumn('c').getAfter('right'), 0);
  }
});

test('committed columnSizing only ever holds in-limit values', () => {
  const table = makeTable(groupOptions);
  const doc = startDrag(
    table,
    table.getCenterHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  doc.dispatch('mouseup', {clientX: 90});

  for (const [id, width] of Object.entries(table.getState().columnSizing)) {
    const def = table.getColumn(id).columnDef;
    assert.ok(width >= def.minSize, `${id} below minSize in columnSizing`);
    assert.ok(width <= def.maxSize, `${id} above maxSize in columnSizing`);
    assert.equal(width, table.getColumn(id).getSize());
  }
  // locked/ghost were never participants, so they have no raw entries.
  assert.deepEqual(Object.keys(table.getState().columnSizing).sort(), [
    'a',
    'b',
    'c',
  ]);
});

test('shrinking redistributes onto minSize boundaries and stops at the reachable total', () => {
  const table = makeTable(groupOptions);
  const doc = startDrag(
    table,
    table.getLeftHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  doc.dispatch('mouseup', {clientX: -1000});

  // Every participant saturates its own minimum; the unspent negative
  // delta cannot push past the floor.
  assert.deepEqual(sizesOf(table, ['a', 'b', 'c']), [80, 60, 50]);
  assert.equal(table.getLeftTotalSize(), 80);
  assert.equal(table.getCenterTotalSize(), 140);
  assert.equal(table.getRightTotalSize(), 50);
});

test('growing past every maxSize stops at the capped total', () => {
  const table = makeTable(groupOptions);
  const doc = startDrag(
    table,
    table.getRightHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  doc.dispatch('mouseup', {clientX: 10000});

  assert.deepEqual(sizesOf(table, ['a', 'b', 'c']), [110, 300, 300]);
});

test('partial saturation keeps distributing the remainder to columns with room', () => {
  const table = makeTable(groupOptions);
  const doc = startDrag(
    table,
    table.getCenterHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  // +30 total: equal thirds of 10 keep every column below its limits.
  doc.dispatch('mousemove', {clientX: 30});
  doc.dispatch('mouseup', {clientX: 30});
  assert.deepEqual(sizesOf(table, ['a', 'b', 'c']), [110, 110, 110]);

  const table2 = makeTable(groupOptions);
  const doc2 = startDrag(
    table2,
    table2.getCenterHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  // +60: a reaches 110 after +10, the remaining +50 splits evenly over b/c.
  doc2.dispatch('mouseup', {clientX: 60});
  assert.deepEqual(sizesOf(table2, ['a', 'b', 'c']), [110, 125, 125]);
});

test('onChange commits while dragging; onEnd only commits on release', () => {
  const onChange = makeTable({...groupOptions, columnResizeMode: 'onChange'});
  const doc = startDrag(
    onChange,
    onChange.getCenterHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  doc.dispatch('mousemove', {clientX: 90});
  assert.deepEqual(sizesOf(onChange, ['a', 'b', 'c']), [110, 140, 140]);
  doc.dispatch('mouseup', {clientX: 90});

  const onEnd = makeTable(groupOptions);
  const docEnd = startDrag(
    onEnd,
    onEnd.getCenterHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  docEnd.dispatch('mousemove', {clientX: 90});
  assert.deepEqual(onEnd.getState().columnSizing, {});
  docEnd.dispatch('mouseup', {clientX: 90});
  assert.deepEqual(sizesOf(onEnd, ['a', 'b', 'c']), [110, 140, 140]);
});

test('touch gestures follow the same group rules as mouse gestures', () => {
  const table = makeTable(groupOptions);
  const doc = startDrag(
    table,
    table.getLeftHeaderGroups()[0].headers[0],
    touchStart(0)
  );
  doc.dispatch('touchmove', touchMove(90));
  assert.deepEqual(table.getState().columnSizing, {});
  doc.dispatch('touchend', touchEnd(90));
  assert.deepEqual(sizesOf(table, ['a', 'b', 'c']), [110, 140, 140]);
});

test('RTL flips the drag sign for both grow and shrink', () => {
  const rtl = makeTable({...groupOptions, columnResizeDirection: 'rtl'});
  const doc = startDrag(
    rtl,
    rtl.getCenterHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  // Dragging toward the left in RTL widens the group.
  doc.dispatch('mouseup', {clientX: -90});
  assert.deepEqual(sizesOf(rtl, ['a', 'b', 'c']), [110, 140, 140]);

  const rtlShrink = makeTable({
    ...groupOptions,
    columnResizeDirection: 'rtl',
  });
  const docShrink = startDrag(
    rtlShrink,
    rtlShrink.getCenterHeaderGroups()[0].headers[0],
    mouseEvent(0)
  );
  docShrink.dispatch('mouseup', {clientX: 30});
  assert.deepEqual(sizesOf(rtlShrink, ['a', 'b', 'c']), [90, 90, 90]);
});

test('columnResizeGroupMode disabled keeps the per-leaf resize behavior', () => {
  const table = makeTable();
  assert.equal(table.options.columnResizeGroupMode, false);
  const doc = makeFakeDocument();
  table
    .getLeftHeaderGroups()[1]
    .headers[0]
    .getResizeHandler(doc)(mouseEvent(0));
  doc.dispatch('mouseup', {clientX: 50});
  // Legacy semantics commit the raw value; getSize still clamps on read.
  assert.equal(table.getState().columnSizing.a, 150);
  assert.equal(table.getColumn('a').getSize(), 110);
  assert.equal(table.getColumn('b').getSize(), 100);
  assert.equal(table.getColumn('c').getSize(), 100);
});

test('a leaf header in group mode still resizes only that leaf', () => {
  const table = makeTable(groupOptions);
  const doc = makeFakeDocument();
  table
    .getCenterHeaderGroups()[1]
    .headers[1] // leaf header for b (depth 1: locked, b)
    .getResizeHandler(doc)(mouseEvent(0));
  doc.dispatch('mouseup', {clientX: 40});
  assert.equal(table.getState().columnSizing.b, 140);
  assert.equal(table.getState().columnSizing.a, undefined);
  assert.equal(table.getState().columnSizing.c, undefined);
});
