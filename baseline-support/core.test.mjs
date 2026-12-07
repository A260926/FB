import assert from 'node:assert/strict';
import { test } from 'node:test';
import DataProxy from '../src/core/data_proxy.js';
import { CellRange } from '../src/core/cell_range.js';

function sheet() {
  return new DataProxy('baseline', {
    view: { width: () => 800, height: () => 600 },
    showToolbar: false, showBottomBar: false,
    row: { len: 20, height: 25 },
    col: { len: 10, width: 100, indexWidth: 60, minWidth: 60 },
  });
}

test('current production: merged-cell selection expands one rectangle', () => {
  const data = sheet();
  data.setData({ merges: ['B2:C3'] });
  assert.equal(data.calSelectedRangeByStart(2, 2).toString(), 'B2:C3');
  data.selector.setIndexes(1, 1);
  assert.equal(data.calSelectedRangeByEnd(3, 3).toString(), 'B2:D4');
  console.log('BASELINE merged selection B2:C3 -> B2:D4');
});

test('current production: single-range style transaction and undo/redo', () => {
  const data = sheet();
  data.setData({ rows: { len: 20, 0: { cells: { 0: { text: 'left' }, 2: { text: 'gap' } } } } });
  data.selector.range = new CellRange(0, 0, 1, 1);
  let changes = 0;
  data.change = () => { changes++; };
  data.setSelectedCellAttr('bgcolor', '#ffcc00');
  assert.equal(changes, 1);
  assert.equal(data.history.undoItems.length, 1);
  assert.equal(data.styles[data.rows.getCell(1, 1).style].bgcolor, '#ffcc00');
  assert.equal(data.rows.getCell(0, 2).style, undefined);
  data.undo();
  assert.equal(data.rows.getCell(0, 0).style, undefined);
  assert.equal(data.rows.getCell(0, 2).text, 'gap');
  data.redo();
  assert.equal(data.styles[data.rows.getCell(0, 0).style].bgcolor, '#ffcc00');
  console.log('BASELINE one notification; one undo; style restored on redo');
});

test('current production: freeze dimensions and cell rectangle use real row/column sizes', () => {
  const data = sheet();
  data.freeze = [2, 2];
  data.rows.setHeight(0, 40);
  data.cols.setWidth(0, 120);
  assert.equal(data.freezeTotalHeight(), 65);
  assert.equal(data.freezeTotalWidth(), 220);
  const rect = data.getRect(new CellRange(2, 2, 3, 3));
  assert.equal(rect.width, 200);
  assert.equal(rect.height, 50);
  console.log('BASELINE freeze 220x65; data rectangle 200x50');
});

test('current production: text-only deletion preserves styles and is reversible', () => {
  const data = sheet();
  data.setData({ styles: [{ bgcolor: '#ff0000' }], rows: { len: 20,
    0: { cells: { 0: { text: 'value', style: 0 }, 2: { text: 'untouched' } } } } });
  data.selector.range = new CellRange(0, 0, 0, 0);
  data.deleteCell('text');
  assert.equal(data.rows.getCell(0, 0).text, undefined);
  assert.equal(data.rows.getCell(0, 0).style, 0);
  assert.equal(data.rows.getCell(0, 2).text, 'untouched');
  data.undo();
  assert.equal(data.rows.getCell(0, 0).text, 'value');
  console.log('BASELINE text delete preserves style and gap; undo restores value');
});
