const {test} = require('node:test');
const assert = require('node:assert/strict');
const {
  makeTable,
  makeColumns,
  makeFakeDocument,
} = require('../fixtures/table.cjs');

const groupOptions = {
  columnResizeGroupMode: true,
  columnResizeMode: 'onEnd',
};
const mouseEvent = (clientX) => ({type: 'mousedown', clientX, persist() {}});

test('captureLayout produces a version:1 snapshot of committed layout only', () => {
  const table = makeTable(groupOptions);
  table.setColumnSizing({a: 105, b: 120, c: 95});

  const snapshot = table.captureLayout();
  assert.equal(snapshot.version, 1);
  assert.deepEqual(snapshot.columnOrder, [
    'locked',
    'b',
    'c',
    'a',
    'ghost',
  ]);
  assert.deepEqual(snapshot.columnPinning, {left: ['a'], right: ['c']});
  assert.deepEqual(snapshot.columnVisibility, {ghost: false});
  assert.deepEqual(snapshot.columnSizing, {a: 105, b: 120, c: 95});
  // Drag-in-progress state is never part of the snapshot.
  assert.equal('columnSizingInfo' in snapshot, false);

  // Snapshots are plain serializable data.
  assert.equal(
    JSON.parse(JSON.stringify(snapshot)).version,
    1
  );
});

test('onChange drag sizes appear in a snapshot only once committed', () => {
  const onChange = makeTable({
    ...groupOptions,
    columnResizeMode: 'onChange',
  });
  const doc = makeFakeDocument();
  onChange
    .getCenterHeaderGroups()[0]
    .headers[0]
    .getResizeHandler(doc)(mouseEvent(0));
  doc.dispatch('mousemove', {clientX: 90});

  const midDrag = onChange.captureLayout();
  assert.deepEqual(
    Object.keys(midDrag.columnSizing).sort(),
    ['a', 'b', 'c']
  );
  assert.deepEqual(
    [midDrag.columnSizing.a, midDrag.columnSizing.b, midDrag.columnSizing.c],
    [110, 140, 140]
  );
  doc.dispatch('mouseup', {clientX: 90});

  // onEnd never writes sizes before release, so a mid-drag snapshot stays clean.
  const onEnd = makeTable(groupOptions);
  const docEnd = makeFakeDocument();
  onEnd
    .getCenterHeaderGroups()[0]
    .headers[0]
    .getResizeHandler(docEnd)(mouseEvent(0));
  docEnd.dispatch('mousemove', {clientX: 90});
  assert.deepEqual(onEnd.captureLayout().columnSizing, {});
  docEnd.dispatch('mouseup', {clientX: 90});
});

test('restoreLayout applies the complete layout in one controlled update', () => {
  const emitted = [];
  const table = makeTable({
    onStateChange: (updater) => {
      table.setOptions((old) => {
        const next =
          typeof updater === 'function' ? updater(old.state) : updater;
        // The consumer must never observe a half-restored partition.
        emitted.push(next);
        return {...old, state: next};
      });
    },
  });

  const snapshot = {
    version: 1,
    columnOrder: ['c', 'a', 'b'],
    columnPinning: {left: ['b'], right: []},
    columnVisibility: {ghost: true},
    columnSizing: {a: 108, b: 150, c: 111},
  };

  table.restoreLayout(snapshot);
  assert.equal(emitted.length, 1);
  const state = emitted[0];
  // New columns not named in the snapshot keep definition order at the end.
  assert.deepEqual(state.columnOrder, [
    'c',
    'a',
    'b',
    'locked',
    'ghost',
  ]);
  assert.deepEqual(state.columnPinning, {left: ['b'], right: []});
  assert.equal(state.columnVisibility.ghost, true);
  assert.deepEqual(state.columnSizing, {a: 108, b: 150, c: 111});
  assert.equal(state.columnSizingInfo.isResizingColumn, false);
  assert.deepEqual(state.columnSizingInfo.columnSizingStart, []);

  // The restored layout is what the table now reports through its features.
  assert.deepEqual(
    table.getLeftVisibleLeafColumns().map((c) => c.id),
    ['b']
  );
  assert.deepEqual(
    table.getCenterVisibleLeafColumns().map((c) => c.id),
    ['c', 'a', 'locked', 'ghost']
  );
  assert.equal(table.getColumn('ghost').getIsVisible(), true);
});

test('restoring the same snapshot twice yields the same state', () => {
  const table = makeTable();
  const snapshot = {
    version: 1,
    columnOrder: ['c', 'a', 'b'],
    columnPinning: {left: ['b'], right: ['c']},
    columnVisibility: {ghost: true},
    columnSizing: {a: 109, b: 150, c: 111},
  };
  table.restoreLayout(snapshot);
  const first = JSON.parse(JSON.stringify(table.getState()));
  table.restoreLayout(snapshot);
  const second = JSON.parse(JSON.stringify(table.getState()));
  assert.deepEqual(second, first);
});

test('deleted columns are ignored and new columns append in definition order', () => {
  const table = makeTable();
  table.setColumnSizing({a: 105, b: 120, c: 95});
  const snapshot = table.captureLayout();

  // b was removed; d is brand new.
  const columnsWithoutB = [
    {
      id: 'metrics',
      columns: [
        {accessorKey: 'a', size: 100, minSize: 80, maxSize: 110},
        {accessorKey: 'c', size: 100, minSize: 50, maxSize: 300},
        {
          accessorKey: 'locked',
          size: 80,
          minSize: 80,
          maxSize: 80,
          enableResizing: false,
        },
        {accessorKey: 'ghost', size: 60, minSize: 30, maxSize: 200},
        {accessorKey: 'd', size: 70, minSize: 40, maxSize: 200},
      ],
    },
  ];
  table.setOptions((old) => ({...old, columns: columnsWithoutB}));
  table.restoreLayout(snapshot);

  const state = table.getState();
  assert.deepEqual(state.columnOrder, [
    'locked',
    'c',
    'a',
    'ghost',
    'd',
  ]);
  assert.deepEqual(state.columnPinning, {left: ['a'], right: ['c']});
  assert.deepEqual(state.columnSizing, {a: 105, c: 95});
  assert.equal('b' in state.columnVisibility, false);
  // The new column keeps its definition size and is not pinned or sized.
  assert.equal(table.getColumn('d').getSize(), 70);
  assert.equal(table.getColumn('d').getIsPinned(), false);
});

test('restored widths are clamped to the current min/max definitions', () => {
  const table = makeTable();
  const snapshot = {
    version: 1,
    columnOrder: [],
    columnPinning: {left: [], right: []},
    columnVisibility: {},
    columnSizing: {a: 500, b: 10},
  };
  table.restoreLayout(snapshot);
  // a maxSize is 110; b minSize is 60.
  assert.equal(table.getState().columnSizing.a, 110);
  assert.equal(table.getState().columnSizing.b, 60);
  for (const [id, width] of Object.entries(table.getState().columnSizing)) {
    const def = table.getColumn(id).columnDef;
    assert.ok(width >= def.minSize && width <= def.maxSize);
  }
});

test('restoring does not re-pin columns that are currently unpinned when the snapshot omits pinning fields', () => {
  const table = makeTable();
  const snapshot = {
    version: 1,
    columnOrder: ['locked', 'b', 'c', 'a', 'ghost'],
    columnPinning: {left: [], right: []},
    columnVisibility: {ghost: false},
    columnSizing: {},
  };
  table.restoreLayout(snapshot);
  assert.deepEqual(table.getState().columnPinning, {left: [], right: []});
  assert.equal(table.getIsSomeColumnsPinned(), false);
});

test('invalid snapshots throw before any state is modified', () => {
  const cases = [
    ['unknown version', {version: 2}],
    ['missing version', {columnOrder: []}],
    ['duplicate order id', {
      version: 1,
      columnOrder: ['a', 'a', 'c'],
      columnPinning: {},
      columnVisibility: {},
      columnSizing: {},
    }],
    ['NaN width', {
      version: 1,
      columnOrder: [],
      columnPinning: {},
      columnVisibility: {},
      columnSizing: {a: NaN},
    }],
    ['infinite width', {
      version: 1,
      columnOrder: [],
      columnPinning: {},
      columnVisibility: {},
      columnSizing: {a: Infinity},
    }],
    ['id pinned on both sides', {
      version: 1,
      columnOrder: [],
      columnPinning: {left: ['a'], right: ['a']},
      columnVisibility: {},
      columnSizing: {},
    }],
    ['non-array columnOrder', {
      version: 1,
      columnOrder: 'a,b',
      columnPinning: {},
      columnVisibility: {},
      columnSizing: {},
    }],
    ['null snapshot', null],
  ];

  for (const [name, candidate] of cases) {
    const table = makeTable();
    const layoutBefore = JSON.stringify({
      columnOrder: table.getState().columnOrder,
      columnPinning: table.getState().columnPinning,
      columnVisibility: table.getState().columnVisibility,
      columnSizing: table.getState().columnSizing,
    });
    assert.throws(() => table.restoreLayout(candidate), undefined, name);
    const layoutAfter = JSON.stringify({
      columnOrder: table.getState().columnOrder,
      columnPinning: table.getState().columnPinning,
      columnVisibility: table.getState().columnVisibility,
      columnSizing: table.getState().columnSizing,
    });
    assert.equal(layoutAfter, layoutBefore, `${name} mutated state`);
  }
});

test('restore during a drag cancels the gesture and stale events cannot overwrite it', () => {
  const table = makeTable(groupOptions);
  // A document that never actually detaches handlers: this proves the
  // gesture-level cancellation guard (not just listener teardown) blocks
  // events from the stale mouse/touch interaction.
  const stickyListeners = new Map();
  const stickyDoc = {
    addEventListener(type, handler) {
      stickyListeners.set(type, handler);
    },
    removeEventListener() {},
    dispatch(type, event) {
      stickyListeners.get(type)?.(event);
    },
    listenerCount: () => stickyListeners.size,
  };

  table
    .getCenterHeaderGroups()[0]
    .headers[0]
    .getResizeHandler(stickyDoc)(mouseEvent(0));
  stickyDoc.dispatch('mousemove', {clientX: 90});
  assert.equal(
    table.getState().columnSizingInfo.isResizingColumn,
    'metrics'
  );
  assert.equal(stickyDoc.listenerCount(), 2);

  const snapshot = {
    version: 1,
    columnOrder: ['locked', 'b', 'c', 'a', 'ghost'],
    columnPinning: {left: ['a'], right: ['c']},
    columnVisibility: {ghost: false},
    columnSizing: {a: 105, b: 105, c: 105},
  };
  table.restoreLayout(snapshot);

  // The resize info was cleared even though the document kept the handlers.
  assert.equal(
    table.getState().columnSizingInfo.isResizingColumn,
    false
  );

  // Old gesture handlers are still installed and still receive events, but
  // must be no-ops now.
  stickyDoc.dispatch('mousemove', {clientX: 500});
  stickyDoc.dispatch('mouseup', {clientX: 500});
  assert.deepEqual(table.getState().columnSizing, {
    a: 105,
    b: 105,
    c: 105,
  });
  assert.equal(
    table.getState().columnSizingInfo.isResizingColumn,
    false
  );
  assert.deepEqual(table.getState().columnPinning, {
    left: ['a'],
    right: ['c'],
  });

  // And with a normal document, teardown removes the listeners as well.
  const table2 = makeTable(groupOptions);
  const doc = makeFakeDocument();
  table2
    .getCenterHeaderGroups()[0]
    .headers[0]
    .getResizeHandler(doc)(mouseEvent(0));
  assert.equal(doc.listenerCount(), 2);
  table2.restoreLayout(snapshot);
  assert.equal(doc.listenerCount(), 0);
});

test('a fresh drag after restore works against the restored layout', () => {
  const table = makeTable(groupOptions);
  table.restoreLayout({
    version: 1,
    columnOrder: ['locked', 'b', 'c', 'a', 'ghost'],
    columnPinning: {left: ['a'], right: ['c']},
    columnVisibility: {ghost: false},
    columnSizing: {a: 110, b: 100, c: 100},
  });

  const doc = makeFakeDocument();
  table
    .getCenterHeaderGroups()[0]
    .headers[0]
    .getResizeHandler(doc)(mouseEvent(0));
  doc.dispatch('mouseup', {clientX: 60});
  // a is already at its 110 cap, so the full +60 splits over b and c.
  assert.equal(table.getColumn('a').getSize(), 110);
  assert.equal(table.getColumn('b').getSize(), 130);
  assert.equal(table.getColumn('c').getSize(), 130);
});

test('snapshot fixture columns stay in sync with the table helper', () => {
  assert.deepEqual(
    makeColumns()[0].columns.map((c) => c.accessorKey),
    ['a', 'b', 'c', 'locked', 'ghost']
  );
});
