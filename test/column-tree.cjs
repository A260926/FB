const {test} = require('../task_support/check.cjs');

let api;
async function load() {
  if (!api) {
    const [tableSupport, dom, fixtures] = await Promise.all([
      import('../task_support/table.mjs'),
      import('../task_support/dom.mjs'),
      import('../fixtures/columns.mjs'),
    ]);
    api = {...tableSupport, ...dom, ...fixtures};
  }
  return api;
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

function titles(comps) {
  return comps.map((c) => c.getDefinition().title);
}

function cellFields(row) {
  return row.getCells().map((c) => c.getField());
}

function domCellFields(row) {
  return Array.from(row.getElement().children)
    .filter((el) => el.classList.contains('tabulator-cell'))
    .map((el) => el.getAttribute('tabulator-field'));
}

function headerKeys(container) {
  return Array.from(container.children)
    .filter((el) => el.classList.contains('tabulator-col'))
    .map((el) => el.getAttribute('tabulator-field') || el.getAttribute('aria-title'));
}

function groupCols(comp) {
  return comp._getSelf().getGroupElement();
}

test('tree', async (t) => {
  const {createTable, settle, byTitle, leafOrder} = await load();

  const {table} = await createTable();
  const inner = byTitle(table, 'Inner');
  const right = byTitle(table, 'Right');
  const left = byTitle(table, 'Left');
  const events = [];
  table.on('columnTreeMoved', (source, oldParent, newParent) => {
    events.push({
      source: source.getDefinition().title,
      oldParent: oldParent ? oldParent.getDefinition().title : null,
      newParent: newParent ? newParent.getDefinition().title : null,
      leafOrder: leafOrder(table),
      rowOrder: table.getRow(1).getCells().map((c) => c.getField()),
      rightWidth: byTitle(table, 'Right').getWidth(),
    });
  });

  //illegal moves leave the tree untouched and stay silent
  t.equal(table.relocateColumn(inner, inner, 'inside'), false); //itself
  t.equal(table.relocateColumn(inner, inner, 'before'), false);
  t.equal(table.relocateColumn(left, inner, 'inside'), false); //ancestor into its descendant
  t.equal(table.relocateColumn(left, table.getColumn('c'), 'before'), false); //ancestor relative to a descendant leaf
  t.equal(table.relocateColumn(byTitle(table, 'A'), table.getColumn('c'), 'inside'), false); //inside only accepts groups
  t.equal(table.relocateColumn(byTitle(table, 'A'), byTitle(table, 'D'), 'below'), false); //unknown placement
  t.equal(table.relocateColumn(table.getColumn('id'), right, 'inside'), false); //frozen source subtree
  t.equal(table.relocateColumn(byTitle(table, 'A'), table.getColumn('id'), 'after'), false); //frozen target subtree
  t.equal(table.relocateColumn(byTitle(table, 'D'), byTitle(table, 'E'), 'before'), false); //already in place
  t.equal(table.relocateColumn(byTitle(table, 'E'), byTitle(table, 'D'), 'after'), false);
  t.deepEqual(leafOrder(table), ['id', 'a', 'b', 'c', 'd', 'e', 'z']);
  t.equal(events.length, 0);

  //components from another table are rejected
  const other = (await createTable()).table;
  t.equal(table.relocateColumn(byTitle(other, 'Inner'), right, 'inside'), false);
  t.equal(table.relocateColumn(inner, byTitle(other, 'D'), 'before'), false);
  t.deepEqual(leafOrder(table), ['id', 'a', 'b', 'c', 'd', 'e', 'z']);
  t.deepEqual(leafOrder(other), ['id', 'a', 'b', 'c', 'd', 'e', 'z']);
  other.destroy();
  t.equal(events.length, 0);

  //row header columns are rejected on both sides
  const headed = (await createTable({rowHeader: true})).table;
  const rowHeader = headed.getColumns(true)[0];
  t.equal(rowHeader._getSelf().isRowHeader, true);
  t.equal(headed.relocateColumn(rowHeader, byTitle(headed, 'D'), 'before'), false);
  t.equal(headed.relocateColumn(byTitle(headed, 'A'), rowHeader, 'after'), false);
  headed.destroy();

  //the documented example: Inner moves inside Right
  t.equal(table.relocateColumn(inner, right, 'inside'), true);
  await settle();

  t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
  t.deepEqual(titles(left.getSubColumns()), ['A']);
  t.deepEqual(titles(right.getSubColumns()), ['D', 'E', 'Inner']);
  t.equal(inner.getParentColumn(), right);
  t.equal(byTitle(table, 'C').getParentColumn(), inner);
  t.equal(byTitle(table, 'A').getParentColumn(), left);

  //the public nested definitions match the same structure
  t.deepEqual(table.getColumnDefinitions().map((d) => [d.title, (d.columns || []).map((x) => x.title)]), [
    ['Key', []],
    ['Left', ['A']],
    ['Right', ['D', 'E', 'Inner']],
    ['Tail', []],
  ]);
  t.deepEqual(byTitle(table, 'Inner').getDefinition().columns.map((d) => d.title), ['B', 'C']);

  //rows, header DOM and row DOM match the same structure
  const row = table.getRow(1);
  t.deepEqual(cellFields(row), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
  t.deepEqual(domCellFields(row), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
  t.deepEqual(headerKeys(table.columnManager.getHeadersElement()), ['id', 'Left', 'Right', 'z']);
  t.deepEqual(headerKeys(groupCols(right)), ['d', 'e', 'Inner']);
  t.deepEqual(headerKeys(groupCols(left)), ['a']);
  t.equal(inner.getElement().parentElement, groupCols(right));

  //group widths follow the visible leaves, header height is realigned
  t.equal(inner.getWidth(), 120);
  t.equal(left.getWidth(), 100);
  t.equal(right.getWidth(), 390);
  t.ok(table.columnManager.getHeadersElement().style.height.length > 0);

  //exactly one event, and reads inside the callback were already consistent
  t.equal(events.length, 1);
  t.equal(events[0].source, 'Inner');
  t.equal(events[0].oldParent, 'Left');
  t.equal(events[0].newParent, 'Right');
  t.deepEqual(events[0].leafOrder, ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
  t.deepEqual(events[0].rowOrder, ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
  t.equal(events[0].rightWidth, 390);

  //dropping where the column already sits is not a change
  t.equal(table.relocateColumn(inner, right, 'inside'), false);
  t.equal(events.length, 1);

  //the hidden leaf travels with the block and reappears in its new home
  t.equal(table.getColumn('b').isVisible(), false);
  table.getColumn('b').show();
  await settle();
  t.equal(table.getColumn('b').isVisible(), true);
  t.equal(inner.getWidth(), 230);
  t.equal(right.getWidth(), 500);
  t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
  t.deepEqual(domCellFields(table.getRow(1)), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
  table.getColumn('b').hide();
  await settle();

  //an emptied group stays in the definition tree and accepts columns back
  t.equal(table.relocateColumn(byTitle(table, 'A'), right, 'inside'), true);
  await settle();
  t.deepEqual(titles(left.getSubColumns()), []);
  t.deepEqual(leafOrder(table), ['id', 'd', 'e', 'b', 'c', 'a', 'z']);
  const leftDef = table.getColumnDefinitions().find((d) => d.title === 'Left');
  t.ok(leftDef);
  t.deepEqual(leftDef.columns, []);
  t.equal(table.relocateColumn(byTitle(table, 'A'), left, 'inside'), true);
  await settle();
  t.deepEqual(titles(left.getSubColumns()), ['A']);
  t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);

  //root level relocation reports null parents
  t.equal(table.relocateColumn(left, right, 'after'), true);
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'd', 'e', 'b', 'c', 'a', 'z']);
  t.deepEqual(headerKeys(table.columnManager.getHeadersElement()), ['id', 'Right', 'Left', 'z']);
  const last = events[events.length - 1];
  t.equal(last.source, 'Left');
  t.equal(last.oldParent, null);
  t.equal(last.newParent, null);

  table.destroy();
});

test('identity', async (t) => {
  const {createTable, settle, byTitle, leafOrder} = await load();

  for (const mode of ['basic', 'virtual']) {
    const {table} = await createTable({renderVertical: mode});
    const row = table.getRow(1);
    const cellC = row.getCell('c');
    const colC = table.getColumn('c');
    const colB = table.getColumn('b');
    const inner = byTitle(table, 'Inner');
    const cellElement = cellC.getElement();
    const headerElement = colC.getElement();

    //open an editor and leave an uncommitted draft inside
    cellC.edit();
    const input = cellElement.querySelector('input');
    t.ok(input);
    input.value = 'draft-kept-' + mode;

    t.equal(table.relocateColumn(inner, byTitle(table, 'Right'), 'inside'), true);
    await settle();

    //components and elements are the same objects after the move
    t.equal(table.getRow(1), row);
    t.equal(row.getCell('c'), cellC);
    t.equal(table.getColumn('c'), colC);
    t.equal(table.getColumn('b'), colB);
    t.equal(row.getCell('c').getElement(), cellElement);
    t.equal(table.getColumn('c').getElement(), headerElement);

    //the editor node and its draft survived the relocation
    const inputAfter = cellElement.querySelector('input');
    t.equal(inputAfter, input);
    t.equal(inputAfter.value, 'draft-kept-' + mode);

    //committing still writes back to the original field
    inputAfter.dispatchEvent(new Event('change'));
    t.equal(cellC.getValue(), 'draft-kept-' + mode);
    t.equal(row.getData().c, 'draft-kept-' + mode);

    //the preserved cell element sits at its new position in the row
    t.deepEqual(domCellFields(row), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
    const kids = Array.from(row.getElement().children);
    t.ok(kids.indexOf(row.getCell('b').getElement()) < kids.indexOf(cellElement));
    t.ok(kids.indexOf(cellElement) < kids.indexOf(row.getCell('z').getElement()));

    table.destroy();
  }
});

test('gesture', async (t) => {
  const {createTable, settle, document, window, byTitle, leafOrder} = await load();

  function mouse(type, x, y) {
    const e = document.createEvent('MouseEvent');
    e.initMouseEvent(type, true, true, window, 1, x, y, x, y, false, false, false, false, 0, null);
    return e;
  }

  async function press(comp) {
    const el = comp.getElement();
    const rect = el.getBoundingClientRect();
    el.dispatchEvent(mouse('mousedown', rect.x + 3, rect.y + 2));
    await sleep(300);
    return el;
  }

  const {table} = await createTable({movableColumnGroups: true});
  const inner = byTitle(table, 'Inner');
  const right = byTitle(table, 'Right');
  const left = byTitle(table, 'Left');
  const rightEl = right.getElement();

  //drag the Inner group into Right through the middle third of its title
  const innerEl = await press(inner);
  t.ok(table.element.querySelector('.tabulator-moving')); //floating copy
  t.deepEqual(leafOrder(table), ['id', 'a', 'b', 'c', 'd', 'e', 'z']); //tree untouched while dragging
  t.deepEqual(cellFields(table.getRow(1)), ['id', 'a', 'b', 'c', 'd', 'e', 'z']);

  const rightRect = rightEl.getBoundingClientRect();
  rightEl.dispatchEvent(mouse('mousemove', rightRect.x + rightRect.width / 2, rightRect.y + 2));
  let marker = table.element.querySelector('.tabulator-col-tree-drop-marker');
  t.ok(marker); //drop marker
  t.ok(marker.classList.contains('tabulator-col-tree-drop-inside'));
  t.deepEqual(leafOrder(table), ['id', 'a', 'b', 'c', 'd', 'e', 'z']); //still untouched

  rightEl.dispatchEvent(mouse('mouseup', rightRect.x + rightRect.width / 2, rightRect.y + 2));
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
  t.equal(inner.getParentColumn(), right);
  t.ok(!table.element.querySelector('.tabulator-moving'));
  t.ok(!table.element.querySelector('.tabulator-col-tree-drop-marker'));

  //the click that follows a drop must not trigger a header sort
  rightEl.dispatchEvent(mouse('click', rightRect.x + rightRect.width / 2, rightRect.y + 2));
  t.deepEqual(table.getSorters(), []);

  //leaf headers split at the midpoint: drag Tail before E (left half)
  const tail = byTitle(table, 'Tail');
  const tailEl = tail.getElement();
  const eEl = table.getColumn('e').getElement();
  await press(tail);
  const eRect = eEl.getBoundingClientRect();
  eEl.dispatchEvent(mouse('mousemove', eRect.x + 2, eRect.y + 2));
  t.ok(table.element.querySelector('.tabulator-col-tree-drop-marker').classList.contains('tabulator-col-tree-drop-before'));
  eEl.dispatchEvent(mouse('mouseup', eRect.x + 2, eRect.y + 2));
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'z', 'e', 'b', 'c']);
  t.equal(tail.getParentColumn(), right);

  //Escape cancels the drag, cleans up and stays silent
  const a = byTitle(table, 'A');
  const aEl = a.getElement();
  const dEl = table.getColumn('d').getElement();
  await press(a);
  t.ok(table.element.querySelector('.tabulator-moving'));
  const dRect = dEl.getBoundingClientRect();
  dEl.dispatchEvent(mouse('mousemove', dRect.x + 2, dRect.y + 2));
  t.ok(table.element.querySelector('.tabulator-col-tree-drop-marker'));
  document.dispatchEvent(new window.Event('keydown', {key: 'Escape', bubbles: true}));
  t.ok(!table.element.querySelector('.tabulator-moving'));
  t.ok(!table.element.querySelector('.tabulator-col-tree-drop-marker'));
  aEl.dispatchEvent(mouse('mouseup', dRect.x + 2, dRect.y + 2));
  aEl.dispatchEvent(mouse('click', dRect.x + 2, dRect.y + 2)); //cancelled drags must not sort either
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'z', 'e', 'b', 'c']);
  t.deepEqual(table.getSorters(), []);

  //drops on frozen columns are illegal and cancel the drag
  const keyEl = table.getColumn('id').getElement();
  await press(a);
  const keyRect = keyEl.getBoundingClientRect();
  keyEl.dispatchEvent(mouse('mousemove', keyRect.x + 2, keyRect.y + 2));
  t.ok(!table.element.querySelector('.tabulator-col-tree-drop-marker'));
  keyEl.dispatchEvent(mouse('mouseup', keyRect.x + 2, keyRect.y + 2));
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'z', 'e', 'b', 'c']);

  //releasing outside the table cancels the drag
  await press(a);
  dEl.dispatchEvent(mouse('mousemove', dRect.x + 2, dRect.y + 2));
  t.ok(table.element.querySelector('.tabulator-col-tree-drop-marker'));
  document.body.dispatchEvent(mouse('mouseup', 1, 1));
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'z', 'e', 'b', 'c']);
  t.ok(!table.element.querySelector('.tabulator-moving'));
  t.ok(!table.element.querySelector('.tabulator-col-tree-drop-marker'));

  //a plain click on a sortable header still sorts afterwards
  await sleep(150);
  dEl.dispatchEvent(mouse('mousedown', dRect.x + 2, dRect.y + 2));
  dEl.dispatchEvent(mouse('mouseup', dRect.x + 2, dRect.y + 2));
  dEl.dispatchEvent(mouse('click', dRect.x + 2, dRect.y + 2));
  await settle();
  t.equal(table.getSorters().length, 1);
  t.equal(table.getSorters()[0].field, 'd');

  //group title left and right thirds mean before and after
  const leftEl = left.getElement();
  await press(tail);
  const leftRect = leftEl.getBoundingClientRect();
  leftEl.dispatchEvent(mouse('mousemove', leftRect.x + leftRect.width / 6, leftRect.y + 2));
  t.ok(table.element.querySelector('.tabulator-col-tree-drop-marker').classList.contains('tabulator-col-tree-drop-before'));
  leftEl.dispatchEvent(mouse('mouseup', leftRect.x + leftRect.width / 6, leftRect.y + 2));
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'z', 'a', 'd', 'e', 'b', 'c']);

  await press(tail);
  const leftRect2 = leftEl.getBoundingClientRect();
  leftEl.dispatchEvent(mouse('mousemove', leftRect2.x + (leftRect2.width * 5) / 6, leftRect2.y + 2));
  t.ok(table.element.querySelector('.tabulator-col-tree-drop-marker').classList.contains('tabulator-col-tree-drop-after'));
  leftEl.dispatchEvent(mouse('mouseup', leftRect2.x + (leftRect2.width * 5) / 6, leftRect2.y + 2));
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'a', 'z', 'd', 'e', 'b', 'c']);

  table.destroy();
});

test('redraw', async (t) => {
  const {createTable, settle, scroll, byTitle, leafOrder} = await load();

  for (const mode of ['basic', 'virtual']) {
    const {table} = await createTable({renderVertical: mode});

    t.equal(table.relocateColumn(byTitle(table, 'Inner'), byTitle(table, 'Right'), 'inside'), true);
    await settle();
    t.deepEqual(leafOrder(table), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);

    //hidden columns reappear in their new home
    table.getColumn('b').show();
    await settle();
    t.equal(table.getColumn('b').isVisible(), true);
    t.equal(byTitle(table, 'Inner').getWidth(), 230);
    t.deepEqual(domCellFields(table.getRow(1)), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);

    //a sorted redraw keeps the relocated column order
    table.setSort('id', 'desc');
    await settle();
    t.equal(table.getRows('active')[0].getIndex(), 32);
    t.deepEqual(cellFields(table.getRow(32)), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
    t.deepEqual(domCellFields(table.getRow(32)), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);

    if (mode === 'virtual') {
      //rows scrolled out and back in still render the new order
      await scroll(table, 550);
      await scroll(table, 0);
      t.deepEqual(cellFields(table.getRow(32)), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
      t.deepEqual(domCellFields(table.getRow(32)), ['id', 'a', 'd', 'e', 'b', 'c', 'z']);
    }

    table.destroy();
  }
});

test('legacy', async (t) => {
  const {createTable, settle, byTitle, leafOrder} = await load();

  //movableColumns on its own keeps the classic behavior
  const {table} = await createTable();
  t.equal(table.options.movableColumnGroups, false);
  t.equal(typeof table.relocateColumn, 'function');

  //the legacy same-parent move still works and still rebuilds cells
  const row = table.getRow(1);
  const before = row.getCell('c');
  let moved = 0;
  table.on('columnMoved', () => moved++);
  table.moveColumn('e', 'd', false);
  await settle();
  t.deepEqual(leafOrder(table), ['id', 'a', 'b', 'c', 'e', 'd', 'z']);
  t.deepEqual(cellFields(row), ['id', 'a', 'b', 'c', 'e', 'd', 'z']);
  t.notEqual(row.getCell('c'), before);
  t.equal(moved, 1);

  //group headers stay unbound without the new option
  const group = byTitle(table, 'Inner')._getSelf();
  const leaf = table.getColumn('c')._getSelf();
  t.equal(group.modules.moveColumn.mousemove, undefined);
  t.equal(typeof leaf.modules.moveColumn.mousemove, 'function');

  table.destroy();
});
