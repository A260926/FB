const {test} = require('node:test');
const assert = require('node:assert/strict');
const {makeTable} = require('../fixtures/table.cjs');
test('pinning, visibility and group totals use real table features', () => {
  const t = makeTable();
  assert.deepEqual(t.getLeftVisibleLeafColumns().map(c=>c.id), ['a']);
  assert.deepEqual(t.getCenterVisibleLeafColumns().map(c=>c.id), ['locked','b']);
  assert.deepEqual(t.getRightVisibleLeafColumns().map(c=>c.id), ['c']);
  assert.deepEqual([t.getLeftTotalSize(),t.getCenterTotalSize(),t.getRightTotalSize(),t.getTotalSize()], [100,180,100,380]);
  assert.equal(t.getCoreRowModel().rows[0].getVisibleCells().length,4);
  console.log('OBS partition widths left=100 center=180 right=100 total=380');
});
test('size limits, hidden leaves and pin offsets retain existing semantics', () => {
  const t=makeTable();
  t.setColumnSizing({a:1000,ghost:190});
  assert.equal(t.getColumn('a').getSize(),110);
  assert.equal(t.getState().columnSizing.a,1000);
  assert.equal(t.getTotalSize(),390);
  t.getColumn('b').pin('left');
  assert.equal(t.getColumn('b').getStart('left'),110);
  assert.deepEqual([t.getLeftTotalSize(),t.getCenterTotalSize(),t.getRightTotalSize()],[210,80,100]);
  assert.equal(t.getColumn('c').getAfter('right'),0);
  console.log('OBS clamped a=110 raw=1000 hidden-excluded=390 repinned-start=110');
});
