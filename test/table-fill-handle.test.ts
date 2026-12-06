import type { Node as PMNode } from 'prosemirror-model';
import { Schema } from 'prosemirror-model';
import { schema as baseSchema } from 'prosemirror-schema-basic';
import type { Selection, Transaction } from 'prosemirror-state';
import { EditorState, TextSelection } from 'prosemirror-state';
import { builders } from 'prosemirror-test-builder';
import { EditorView } from 'prosemirror-view';
import {
  afterAll,
  afterEach,
  beforeAll,
  describe,
  expect,
  it,
  vi,
} from 'vitest';

import {
  CellSelection,
  TableMap,
  fillCellSelection,
  tableEditing,
  tableFillHandle,
  tableNodes,
} from '../src';
import type { FillCellSelectionTarget } from '../src';

// ---------------------------------------------------------------------------
// Schema / builders (same shape as test/build.ts plus a custom cell attr so
// that copying of custom attributes can be asserted).
// ---------------------------------------------------------------------------

const schema = new Schema({
  nodes: baseSchema.spec.nodes.append(
    tableNodes({
      tableGroup: 'block',
      cellContent: 'block+',
      cellAttributes: {
        tone: { default: 'plain' },
      },
    }),
  ),
  marks: baseSchema.spec.marks,
});

const nodeBuilders = builders(schema, {
  p: { nodeType: 'paragraph' },
  tr: { nodeType: 'table_row' },
  td: { nodeType: 'table_cell' },
  th: { nodeType: 'table_header' },
});
const { doc, table, tr, p, td, th } = nodeBuilders;

// ---------------------------------------------------------------------------
// Fixed layout. happy-dom performs no layout, so cell rectangles and
// coordinate -> grid mapping are pinned to a deterministic grid.
// ---------------------------------------------------------------------------

const LAYOUT = { ox: 24, oy: 32, cw: 48, rh: 30 };

function center(r: number, c: number): { x: number; y: number } {
  return {
    x: LAYOUT.ox + c * LAYOUT.cw + LAYOUT.cw / 2,
    y: LAYOUT.oy + r * LAYOUT.rh + LAYOUT.rh / 2,
  };
}

function rectLike(
  left: number,
  top: number,
  width: number,
  height: number,
): DOMRect {
  return {
    x: left,
    y: top,
    left,
    top,
    right: left + width,
    bottom: top + height,
    width,
    height,
    toJSON() {},
  };
}

function domCellRect(element: HTMLElement): DOMRect {
  const row = element.parentElement;
  const tableEl = element.closest('table');
  let r = 0;
  let c = 0;
  if (row && tableEl) {
    const rows = Array.from(tableEl.querySelectorAll('tr'));
    r = rows.indexOf(row as HTMLTableRowElement);
    c = Array.from(row.children).indexOf(element);
  }
  return rectLike(
    LAYOUT.ox + c * LAYOUT.cw,
    LAYOUT.oy + r * LAYOUT.rh,
    LAYOUT.cw,
    LAYOUT.rh,
  );
}

beforeAll(() => {
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(
    function (this: HTMLElement) {
      if (this.tagName === 'TD' || this.tagName === 'TH') {
        return domCellRect(this);
      }
      // happy-dom reports zero-sized rects for layout anyway.
      return rectLike(0, 0, 0, 0);
    },
  );
});

afterAll(() => {
  vi.restoreAllMocks();
});

// ---------------------------------------------------------------------------
// Document / grid helpers
// ---------------------------------------------------------------------------

interface TableLocation {
  table: PMNode;
  tableStart: number;
}

function findTable(docNode: PMNode): TableLocation | null {
  let found: TableLocation | null = null;
  docNode.descendants((node, pos) => {
    if (node.type.spec.tableRole === 'table') {
      found = { table: node, tableStart: pos + 1 };
      return false;
    }
    return true;
  });
  return found;
}

function cellDocPos(
  docNode: PMNode,
  r: number,
  c: number,
): { pos: number; map: TableMap; table: PMNode; tableStart: number } {
  const location = findTable(docNode)!;
  const map = TableMap.get(location.table);
  const rel = map.map[r * map.width + c];
  return { ...location, map, pos: location.tableStart + rel };
}

function cellSelection(
  docNode: PMNode,
  anchor: [number, number],
  head: [number, number],
): CellSelection {
  const anchorPos = cellDocPos(docNode, anchor[0], anchor[1]).pos;
  const headPos = cellDocPos(docNode, head[0], head[1]).pos;
  return new CellSelection(
    docNode.resolve(anchorPos),
    docNode.resolve(headPos),
  );
}

function textGrid(docNode: PMNode): string[][] {
  const { table: tableNode } = findTable(docNode)!;
  const map = TableMap.get(tableNode);
  const grid: string[][] = [];
  for (let r = 0; r < map.height; r++) {
    const row: string[] = [];
    for (let c = 0; c < map.width; c++) {
      const cell = tableNode.nodeAt(map.map[r * map.width + c])!;
      row.push(cell.textContent ?? '');
    }
    grid.push(row);
  }
  return grid;
}

interface CellSignature {
  l: number;
  t: number;
  r: number;
  b: number;
  cs: number;
  rs: number;
  text: string;
  cw: number[] | null;
  role: string;
  tone: string;
}

function distinctCellSignatures(docNode: PMNode): CellSignature[] {
  const { table: tableNode } = findTable(docNode)!;
  const map = TableMap.get(tableNode);
  return map
    .cellsInRect({ left: 0, top: 0, right: map.width, bottom: map.height })
    .map((pos) => {
      const cell = tableNode.nodeAt(pos)!;
      const rect = map.findCell(pos);
      const attrs = cell.attrs as {
        colspan: number;
        rowspan: number;
        colwidth: number[] | null;
        tone: string;
      };
      return {
        l: rect.left,
        t: rect.top,
        r: rect.right,
        b: rect.bottom,
        cs: attrs.colspan,
        rs: attrs.rowspan,
        text: cell.textContent ?? '',
        cw: attrs.colwidth,
        role: cell.type.spec.tableRole as string,
        tone: attrs.tone,
      };
    })
    .sort((a, b) => a.t - b.t || a.l - b.l);
}

// ---------------------------------------------------------------------------
// Real EditorView harness in happy-dom
// ---------------------------------------------------------------------------

interface Harness {
  container: HTMLDivElement;
  view: EditorView;
  transactions: Transaction[];
  destroy: () => void;
}

const harnesses: Harness[] = [];

function createHarness(docNode: PMNode, selection?: Selection): Harness {
  const container = document.createElement('div');
  document.body.appendChild(container);
  const transactions: Transaction[] = [];

  const state = EditorState.create({
    doc: docNode,
    selection: selection ?? cellSelection(docNode, [0, 0], [1, 1]),
    plugins: [tableEditing(), tableFillHandle()],
  });

  const view = new EditorView(container, {
    state,
    dispatchTransaction(tr: Transaction) {
      const result = view.state.applyTransaction(tr);
      transactions.push(...result.transactions);
      view.updateState(result.state);
    },
  });

  // Pin coordinate -> logical slot resolution to the fixed layout grid
  // and the live document map (so transactions that shift the table
  // are reflected immediately).
  view.posAtCoords = (coords: { left: number; top: number }) => {
    const c = Math.floor((coords.left - LAYOUT.ox) / LAYOUT.cw);
    const r = Math.floor((coords.top - LAYOUT.oy) / LAYOUT.rh);
    const location = findTable(view.state.doc);
    if (!location) return null;
    const map = TableMap.get(location.table);
    if (r < 0 || c < 0 || r >= map.height || c >= map.width) return null;
    const rel = map.map[r * map.width + c];
    const inside = location.tableStart + rel + 1;
    return { pos: inside, inside, affinity: 1 as const };
  };

  const harness: Harness = {
    container,
    view,
    transactions,
    destroy() {
      if (!view.isDestroyed) view.destroy();
      container.remove();
    },
  };
  harnesses.push(harness);
  return harness;
}

afterEach(() => {
  while (harnesses.length > 0) harnesses.pop()!.destroy();
});

// ---------------------------------------------------------------------------
// DOM event helpers
// ---------------------------------------------------------------------------

function mouseEvent(
  target: EventTarget,
  type: string,
  x: number,
  y: number,
  button = 0,
): MouseEvent {
  const event = new MouseEvent(type, {
    bubbles: true,
    cancelable: true,
    button,
    clientX: x,
    clientY: y,
  });
  target.dispatchEvent(event);
  return event;
}

function keyEvent(target: EventTarget, key: string): KeyboardEvent {
  const event = new KeyboardEvent('keydown', {
    key,
    bubbles: true,
    cancelable: true,
  });
  target.dispatchEvent(event);
  return event;
}

function handleOf(h: Harness): HTMLElement {
  const handle = h.container.querySelector<HTMLElement>('.table-fill-handle');
  if (!handle) throw new Error('fill handle not rendered');
  return handle;
}

function previewOf(h: Harness): HTMLElement {
  const preview = h.container.querySelector<HTMLElement>('.table-fill-preview');
  if (!preview) throw new Error('fill preview not rendered');
  return preview;
}

function startDrag(h: Harness, r: number, c: number): void {
  const handle = handleOf(h);
  const start = center(0, 0);
  mouseEvent(handle, 'mousedown', start.x, start.y);
  const point = center(r, c);
  mouseEvent(window, 'mousemove', point.x, point.y);
}

function moveTo(h: Harness, r: number, c: number): void {
  const point = center(r, c);
  mouseEvent(window, 'mousemove', point.x, point.y);
}

function releaseAt(h: Harness, r: number, c: number): void {
  const point = center(r, c);
  mouseEvent(window, 'mouseup', point.x, point.y);
}

function releaseAtCoords(h: Harness, x: number, y: number): void {
  mouseEvent(window, 'mouseup', x, y);
}

// ---------------------------------------------------------------------------
// Fixture documents
// ---------------------------------------------------------------------------

// Plain 4x4 grid, cell text is "rowcol".
function grid4Doc(): PMNode {
  return gridDoc(4, 4);
}

// Regular rows x cols grid with cell text "r{c}".
function gridDoc(rows: number, cols: number): PMNode {
  const rowNodes: ReturnType<typeof tr>[] = [];
  for (let r = 0; r < rows; r++) {
    const cells: PMNode[] = [];
    for (let c = 0; c < cols; c++) cells.push(td(p(`${r}${c}`)));
    rowNodes.push(tr(...cells));
  }
  return doc(table(...rowNodes));
}

// 4x4 grid whose top-left 2x2 source carries rich content: a strong
// mark, an embedded image node, a header cell and custom attributes.
function richSourceDoc(): PMNode {
  const strong = schema.marks.strong.create();
  const image = schema.nodes.image.create({
    src: 'data:image/png;base64,',
    alt: 'img',
  });
  return doc(
    table(
      tr(
        td({ tone: 'alpha' }, p(schema.text('A', [strong]), image)),
        th({ tone: 'beta' }, p('B')),
        td({ tone: 'c' }, p('C')),
        td({ tone: 'd' }, p('D')),
      ),
      tr(
        td({ tone: 'e' }, p('E')),
        td({ tone: 'f' }, p('F')),
        td({ tone: 'g' }, p('G')),
        td({ tone: 'h' }, p('H')),
      ),
      tr(
        td({ tone: 'i' }, p('I')),
        td({ tone: 'j' }, p('J')),
        td({ tone: 'k' }, p('K')),
        td({ tone: 'l' }, p('L')),
      ),
      tr(
        td({ tone: 'm' }, p('M')),
        td({ tone: 'n' }, p('N')),
        td({ tone: 'o' }, p('O')),
        td({ tone: 'p' }, p('P')),
      ),
    ),
  );
}

// 4x4 table with a colspan-2 merge in row 1 starting at column 0, so a
// target boundary at right=2 cuts through it.
function cutMergeDoc(): PMNode {
  return doc(
    table(
      tr(td(p('S')), td(p('a')), td(p('b')), td(p('c'))),
      tr(td({ colspan: 2 }, p('MERGE')), td(p('d')), td(p('e'))),
      tr(td(p('r2c0')), td(p('r2c1')), td(p('r2c2')), td(p('r2c3'))),
      tr(td(p('r3c0')), td(p('r3c1')), td(p('r3c2')), td(p('r3c3'))),
    ),
  );
}

// 6x6 table with a regular 2x2 source at the top-left and a colspan-2
// merge at row 2 columns 3-4 that crosses the snapped {right: 4}
// boundary when dragging to slot (3,3).
function crossMergeDoc(): PMNode {
  const cell = (r: number, c: number, text?: string) =>
    td(p(text ?? `${r}${c}`));
  return doc(
    table(
      tr(
        td(p('S00')),
        td(p('S01')),
        cell(0, 2),
        cell(0, 3),
        cell(0, 4),
        cell(0, 5),
      ),
      tr(
        td(p('S10')),
        td(p('S11')),
        cell(1, 2),
        cell(1, 3),
        cell(1, 4),
        cell(1, 5),
      ),
      tr(
        cell(2, 0),
        cell(2, 1),
        cell(2, 2),
        td({ colspan: 2 }, p('CROSS')),
        cell(2, 5),
      ),
      tr(
        cell(3, 0),
        cell(3, 1),
        cell(3, 2),
        cell(3, 3),
        cell(3, 4),
        cell(3, 5),
      ),
      tr(
        cell(4, 0),
        cell(4, 1),
        cell(4, 2),
        cell(4, 3),
        cell(4, 4),
        cell(4, 5),
      ),
      tr(
        cell(5, 0),
        cell(5, 1),
        cell(5, 2),
        cell(5, 3),
        cell(5, 4),
        cell(5, 5),
      ),
    ),
  );
}

// 6x6 table. The top-left 3x3 block is a source pattern with both
// horizontal (colspan) and vertical (rowspan) merges. Every logical
// column carries a distinct old width W[c].
const W = [100, 200, 300, 400, 500, 600];

function widthAttr(...cols: number[]) {
  return { colwidth: cols.map((c) => W[c]) };
}

function mergePatternDoc(): PMNode {
  return doc(
    table(
      // row 0: H spans cols 0-1; R02 at col 2; destination cols 3-5
      tr(
        td({ colspan: 2, ...widthAttr(0, 1), tone: 'H' }, p('H')),
        td({ ...widthAttr(2) }, p('R02')),
        td({ ...widthAttr(3) }, p('d03')),
        td({ ...widthAttr(4) }, p('d04')),
        td({ ...widthAttr(5) }, p('d05')),
      ),
      // row 1: V spans rows 1-2 at col 0; HV spans cols 1-2
      tr(
        td({ rowspan: 2, ...widthAttr(0), tone: 'V' }, p('V')),
        td({ colspan: 2, ...widthAttr(1, 2), tone: 'HV' }, p('HV')),
        td({ ...widthAttr(3) }, p('d13')),
        td({ ...widthAttr(4) }, p('d14')),
        td({ ...widthAttr(5) }, p('d15')),
      ),
      // row 2: col 0 covered by V; b1/b2 at cols 1-2
      tr(
        td({ ...widthAttr(1) }, p('b1')),
        td({ ...widthAttr(2) }, p('b2')),
        td({ ...widthAttr(3) }, p('d23')),
        td({ ...widthAttr(4) }, p('d24')),
        td({ ...widthAttr(5) }, p('d25')),
      ),
      // rows 3-5: plain destination cells with consistent widths
      tr(
        td({ ...widthAttr(0) }, p('r3c0')),
        td({ ...widthAttr(1) }, p('r3c1')),
        td({ ...widthAttr(2) }, p('r3c2')),
        td({ ...widthAttr(3) }, p('r3c3')),
        td({ ...widthAttr(4) }, p('r3c4')),
        td({ ...widthAttr(5) }, p('r3c5')),
      ),
      tr(
        td({ ...widthAttr(0) }, p('r4c0')),
        td({ ...widthAttr(1) }, p('r4c1')),
        td({ ...widthAttr(2) }, p('r4c2')),
        td({ ...widthAttr(3) }, p('r4c3')),
        td({ ...widthAttr(4) }, p('r4c4')),
        td({ ...widthAttr(5) }, p('r4c5')),
      ),
      tr(
        td({ ...widthAttr(0) }, p('r5c0')),
        td({ ...widthAttr(1) }, p('r5c1')),
        td({ ...widthAttr(2) }, p('r5c2')),
        td({ ...widthAttr(3) }, p('r5c3')),
        td({ ...widthAttr(4) }, p('r5c4')),
        td({ ...widthAttr(5) }, p('r5c5')),
      ),
    ),
  );
}

// 4x2 table whose source is one colspan-2 cell with no colwidth; used
// to check colwidth rebuild from mixed/zero target column widths.
function colwidthRebuildDoc(): PMNode {
  return doc(
    table(
      tr(
        td({ colspan: 2 }, p('P')),
        td({ colwidth: [40] }, p('c2')),
        td(p('c3')),
      ),
      tr(td(p('r1c0')), td(p('r1c1')), td(p('r1c2')), td(p('r1c3'))),
    ),
  );
}

function insertParagraphBeforeTable(view: EditorView, text = 'INSERTED'): void {
  const paragraph = schema.nodes.paragraph.create(null, schema.text(text));
  view.dispatch(view.state.tr.insert(0, paragraph));
}

function deleteLastTableRow(view: EditorView): void {
  let lastRowPos = -1;
  let lastRowSize = 0;
  view.state.doc.descendants((node, pos) => {
    if (node.type.spec.tableRole === 'row') {
      lastRowPos = pos;
      lastRowSize = node.nodeSize;
    }
  });
  view.dispatch(view.state.tr.delete(lastRowPos, lastRowPos + lastRowSize));
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

describe('tableFillHandle plugin', () => {
  it('renders a handle at the CellSelection corner and hides without one', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const handle = handleOf(h);
    expect(handle).toBeTruthy();
    expect(handle.getAttribute('aria-label')).toContain('fill');
    // The handle is a real DOM element inside the editor's mount.
    expect(h.container.contains(handle)).toBe(true);
    // Fixed layout places it at the bottom-right corner of the 2x2 source.
    expect(handle.style.left).toBe('120px');
    expect(handle.style.top).toBe('92px');

    // A plain text cursor in a cell hides the handle.
    const textPos = cellDocPos(d, 0, 0).pos + 2;
    const textH = createHarness(d, TextSelection.create(d, textPos));
    expect(handleOf(textH).style.display).toBe('none');

    // Switching to a CellSelection shows the handle again.
    textH.view.dispatch(
      textH.view.state.tr.setSelection(cellSelection(d, [0, 0], [1, 1])),
    );
    expect(handleOf(textH).style.display).not.toBe('none');
    expect(handleOf(textH).style.left).toBe('120px');
  });

  it('drags a preview with zero writes, commits once, and matches the command', () => {
    const mouseDoc = richSourceDoc();
    const mouseSel = cellSelection(mouseDoc, [0, 0], [1, 1]);
    const h = createHarness(mouseDoc, mouseSel);
    const preview = previewOf(h);
    const overlay = h.container.querySelector('.table-fill-overlay')!;

    // Mousedown starts the gesture and shows the source-sized preview.
    const handle = handleOf(h);
    mouseEvent(handle, 'mousedown', center(0, 0).x, center(0, 0).y);
    expect(preview.style.display).toBe('block');
    expect(overlay.classList.contains('is-dragging')).toBe(true);
    expect(h.transactions).toHaveLength(0);

    // Drag to the bottom-right slot of the 4x4 grid: source is 2x2,
    // so the snapped target is exactly {bottom: 4, right: 4}.
    moveTo(h, 3, 3);
    expect(h.transactions).toHaveLength(0); // preview only: no document writes
    expect(preview.classList.contains('table-fill-preview-valid')).toBe(true);
    expect(preview.classList.contains('table-fill-preview-invalid')).toBe(
      false,
    );
    // Preview rectangle spans the pinned source top-left to target corner.
    expect(preview.style.left).toBe(`${LAYOUT.ox}px`);
    expect(preview.style.top).toBe(`${LAYOUT.oy}px`);
    expect(preview.style.width).toBe(`${4 * LAYOUT.cw}px`);
    expect(preview.style.height).toBe(`${4 * LAYOUT.rh}px`);

    // Release commits through the public command: exactly one applied
    // transaction (no appended fix/normalize transaction).
    releaseAt(h, 3, 3);
    expect(h.transactions).toHaveLength(1);
    expect(h.transactions[0].docChanged).toBe(true);
    expect(preview.style.display).toBe('none');
    expect(overlay.classList.contains('is-dragging')).toBe(false);

    const state = h.view.state;
    const location = findTable(state.doc)!;
    const map = TableMap.get(location.table);
    expect(map.width).toBe(4);
    expect(map.height).toBe(4);
    expect(map.problems).toBeNull();
    expect(textGrid(state.doc)).toEqual([
      ['A', 'B', 'A', 'B'],
      ['E', 'F', 'E', 'F'],
      ['A', 'B', 'A', 'B'],
      ['E', 'F', 'E', 'F'],
    ]);

    // Rich content, marks, embedded nodes, header type and custom attrs
    // are copied into every periodic block.
    const copyA = location.table.nodeAt(map.map[0 * 4 + 2])!;
    expect(copyA.type.name).toBe('table_cell');
    expect((copyA.attrs as { tone: string }).tone).toBe('alpha');
    expect(copyA.textContent).toBe('A');
    let hasStrong = false;
    let hasImage = false;
    copyA.descendants((node) => {
      if (node.isText && node.marks.some((mark) => mark.type.name === 'strong'))
        hasStrong = true;
      if (node.type.name === 'image') hasImage = true;
    });
    expect(hasStrong).toBe(true);
    expect(hasImage).toBe(true);

    const copyB = location.table.nodeAt(map.map[0 * 4 + 3])!;
    expect(copyB.type.name).toBe('table_header');
    expect((copyB.attrs as { tone: string }).tone).toBe('beta');

    // The original source block is retained with its content/attrs.
    const sourceA = location.table.nodeAt(map.map[0 * 4 + 0])!;
    expect(sourceA.type.name).toBe('table_cell');
    expect((sourceA.attrs as { tone: string }).tone).toBe('alpha');
    expect(sourceA.textContent).toBe('A');
    const sourceB = location.table.nodeAt(map.map[0 * 4 + 1])!;
    expect(sourceB.type.name).toBe('table_header');

    // The resulting selection covers the whole target and keeps the
    // forward anchor/head orientation (anchor top-left, head bottom-right).
    const selection = state.selection as CellSelection;
    expect(selection).toBeInstanceOf(CellSelection);
    expect(selection.$anchorCell.pos).toBe(cellDocPos(state.doc, 0, 0).pos);
    expect(selection.$headCell.pos).toBe(cellDocPos(state.doc, 3, 3).pos);

    // The resting handle moved to the new target's bottom-right corner.
    expect(handle.style.display).not.toBe('none');
    expect(handle.style.left).toBe('216px'); // rect.right of slot (3,3)
    expect(handle.style.top).toBe('152px'); // rect.bottom of slot (3,3)

    // The public command on an identical document yields the same result.
    const commandDoc = richSourceDoc();
    const commandSel = cellSelection(commandDoc, [0, 0], [1, 1]);
    const commandH = createHarness(commandDoc, commandSel);
    const ok = fillCellSelection({ bottom: 4, right: 4 })(
      commandH.view.state,
      commandH.view.dispatch,
    );
    expect(ok).toBe(true);
    expect(commandH.transactions).toHaveLength(1);
    expect(commandH.view.state.doc.toJSON()).toEqual(state.doc.toJSON());
    expect(commandH.view.state.selection.toJSON()).toEqual(
      state.selection.toJSON(),
    );
  });

  it('fills only a partial target and leaves cells outside it unchanged', () => {
    // Diagonal partial fill via the mouse: 2x2 source in a 6x6 table,
    // dragged to the snapped 4x4 target at the top-left.
    const d = gridDoc(6, 6);
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    startDrag(h, 3, 3);
    releaseAt(h, 3, 3);
    expect(h.transactions).toHaveLength(1);
    expect(textGrid(h.view.state.doc)).toEqual([
      ['00', '01', '00', '01', '04', '05'],
      ['10', '11', '10', '11', '14', '15'],
      ['00', '01', '00', '01', '24', '25'],
      ['10', '11', '10', '11', '34', '35'],
      ['40', '41', '42', '43', '44', '45'],
      ['50', '51', '52', '53', '54', '55'],
    ]);
    const sel = h.view.state.selection as CellSelection;
    const loc = findTable(h.view.state.doc)!;
    const rect = TableMap.get(loc.table).rectBetween(
      sel.$anchorCell.pos - sel.$anchorCell.start(-1),
      sel.$headCell.pos - sel.$headCell.start(-1),
    );
    expect(rect).toEqual({ left: 0, top: 0, right: 4, bottom: 4 });
    expect(TableMap.get(loc.table).problems).toBeNull();

    // Horizontal-only fill: top two rows across all six columns.
    const hd = gridDoc(4, 6);
    const hh = createHarness(hd, cellSelection(hd, [0, 0], [1, 1]));
    expect(
      fillCellSelection({ bottom: 2, right: 6 })(
        hh.view.state,
        hh.view.dispatch,
      ),
    ).toBe(true);
    expect(textGrid(hh.view.state.doc)).toEqual([
      ['00', '01', '00', '01', '00', '01'],
      ['10', '11', '10', '11', '10', '11'],
      ['20', '21', '22', '23', '24', '25'],
      ['30', '31', '32', '33', '34', '35'],
    ]);

    // Vertical-only fill: first two columns down all six rows.
    const vd = gridDoc(6, 4);
    const vh = createHarness(vd, cellSelection(vd, [0, 0], [1, 1]));
    expect(
      fillCellSelection({ bottom: 6, right: 2 })(
        vh.view.state,
        vh.view.dispatch,
      ),
    ).toBe(true);
    expect(textGrid(vh.view.state.doc)).toEqual([
      ['00', '01', '02', '03'],
      ['10', '11', '12', '13'],
      ['00', '01', '22', '23'],
      ['10', '11', '32', '33'],
      ['00', '01', '42', '43'],
      ['10', '11', '52', '53'],
    ]);
  });

  it('returns false for invalid targets without touching the document', () => {
    const d = grid4Doc();
    const state = EditorState.create({
      doc: d,
      selection: cellSelection(d, [0, 0], [1, 1]),
      plugins: [tableEditing()],
    });
    const originalJSON: unknown = state.doc.toJSON();
    const dispatch = vi.fn();

    const invalidTargets: FillCellSelectionTarget[] = [
      { bottom: 3, right: 4 }, // height 3 is not a multiple of source height 2
      { bottom: 4, right: 3 }, // width 3 is not a multiple of source width 2
      { bottom: 6, right: 4 }, // bottom beyond table height 4
      { bottom: 4, right: 6 }, // right beyond table width 4
      { bottom: 1, right: 4 }, // target does not contain the source height
      { bottom: 4, right: 1 }, // target does not contain the source width
      { bottom: 4.5, right: 4 }, // non-integer bound
      { bottom: Number.NaN, right: 4 },
    ];
    for (const target of invalidTargets) {
      dispatch.mockClear();
      const ok = fillCellSelection(target)(state, dispatch);
      expect(ok).toBe(false);
      expect(dispatch).not.toHaveBeenCalled();
      expect(state.doc.toJSON()).toEqual(originalJSON);
    }

    // Non-CellSelection.
    const textState = EditorState.create({
      doc: doc(p('hello')),
      selection: TextSelection.create(doc(p('hello')), 2),
      plugins: [tableEditing()],
    });
    expect(
      fillCellSelection({ bottom: 2, right: 2 })(textState, dispatch),
    ).toBe(false);
    expect(dispatch).not.toHaveBeenCalled();

    // A target boundary cutting a merged cell is rejected. The MERGE
    // cell in row 1 spans columns 0-1, so the target right bound 1 cuts
    // through its span.
    const cutDocNode = cutMergeDoc();
    const cutState = EditorState.create({
      doc: cutDocNode,
      selection: cellSelection(cutDocNode, [0, 0], [0, 0]),
      plugins: [tableEditing()],
    });
    expect(fillCellSelection({ bottom: 3, right: 1 })(cutState, dispatch)).toBe(
      false,
    );
    expect(dispatch).not.toHaveBeenCalled();
    expect(cutState.doc.toJSON()).toEqual(cutDocNode.toJSON());
  });

  it('rejects a drag that cuts a merge and allows an immediate retry', () => {
    const d = crossMergeDoc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const preview = previewOf(h);

    // Dragging to slot (3,3) snaps the 2x2 source to {bottom: 4,
    // right: 4}; the CROSS merge at row 2 cols 3-4 crosses the right
    // boundary, so the preview is invalid and release writes nothing.
    startDrag(h, 3, 3);
    expect(preview.classList.contains('table-fill-preview-invalid')).toBe(true);
    expect(preview.classList.contains('table-fill-preview-valid')).toBe(false);
    releaseAt(h, 3, 3);
    expect(h.transactions).toHaveLength(0);
    expect(preview.style.display).toBe('none');
    expect(textGrid(h.view.state.doc)[2][3]).toBe('CROSS');

    // Retry with the whole 6x6 target: the internal merge is overwritten
    // by the periodic 2x2 source pattern.
    startDrag(h, 5, 5);
    expect(preview.classList.contains('table-fill-preview-valid')).toBe(true);
    releaseAt(h, 5, 5);
    expect(h.transactions).toHaveLength(1);
    expect(textGrid(h.view.state.doc)).toEqual([
      ['S00', 'S01', 'S00', 'S01', 'S00', 'S01'],
      ['S10', 'S11', 'S10', 'S11', 'S10', 'S11'],
      ['S00', 'S01', 'S00', 'S01', 'S00', 'S01'],
      ['S10', 'S11', 'S10', 'S11', 'S10', 'S11'],
      ['S00', 'S01', 'S00', 'S01', 'S00', 'S01'],
      ['S10', 'S11', 'S10', 'S11', 'S10', 'S11'],
    ]);
    const map = TableMap.get(findTable(h.view.state.doc)!.table);
    expect(map.problems).toBeNull();
    // The crossing merge is gone; the grid is a regular 6x6 repetition.
    expect(map.map[2 * 6 + 3]).not.toBe(map.map[2 * 6 + 4]);
  });

  it('repeats bidirectional merged source blocks and rebuilds colwidth', () => {
    const mouseDoc = mergePatternDoc();
    const h = createHarness(mouseDoc, cellSelection(mouseDoc, [0, 0], [2, 2]));
    startDrag(h, 5, 5);
    releaseAt(h, 5, 5);
    expect(h.transactions).toHaveLength(1);

    const signatures = distinctCellSignatures(h.view.state.doc);
    const expected: CellSignature[] = [];
    const pattern: Array<{
      t: number;
      l: number;
      cs: number;
      rs: number;
      text: string;
      widthCols: number[];
    }> = [
      { t: 0, l: 0, cs: 2, rs: 1, text: 'H', widthCols: [0, 1] },
      { t: 0, l: 2, cs: 1, rs: 1, text: 'R02', widthCols: [2] },
      { t: 1, l: 0, cs: 1, rs: 2, text: 'V', widthCols: [0] },
      { t: 1, l: 1, cs: 2, rs: 1, text: 'HV', widthCols: [1, 2] },
      { t: 2, l: 1, cs: 1, rs: 1, text: 'b1', widthCols: [1] },
      { t: 2, l: 2, cs: 1, rs: 1, text: 'b2', widthCols: [2] },
    ];
    for (const blockRow of [0, 1]) {
      for (const blockCol of [0, 1]) {
        for (const p of pattern) {
          const originT = blockRow * 3 + p.t;
          const originL = blockCol * 3 + p.l;
          expected.push({
            t: originT,
            l: originL,
            r: originL + p.cs,
            b: originT + p.rs,
            cs: p.cs,
            rs: p.rs,
            text: p.text,
            cw: p.widthCols.map((col) => W[blockCol * 3 + col]),
            role: 'cell',
            tone:
              p.text === 'H' || p.text === 'V' || p.text === 'HV'
                ? p.text
                : 'plain',
          });
        }
      }
    }
    expected.sort((a, b) => a.t - b.t || a.l - b.l);
    expect(signatures).toEqual(expected);

    const map = TableMap.get(findTable(h.view.state.doc)!.table);
    expect(map.width).toBe(6);
    expect(map.height).toBe(6);
    expect(map.problems).toBeNull();
    // No half spans inside repeated blocks: specific merge equalities.
    expect(map.map[0]).toBe(map.map[1]); // H colspan 2 at (0,0)
    expect(map.map[1 * 6 + 0]).toBe(map.map[2 * 6 + 0]); // V rowspan 2
    expect(map.map[1 * 6 + 1]).toBe(map.map[1 * 6 + 2]); // HV colspan 2
    expect(map.map[3 * 6 + 3]).toBe(map.map[3 * 6 + 4]); // repeated H
    expect(map.map[4 * 6 + 3]).toBe(map.map[5 * 6 + 3]); // repeated V

    // Direct command on an identical document is result-identical.
    const commandDoc = mergePatternDoc();
    const commandH = createHarness(
      commandDoc,
      cellSelection(commandDoc, [0, 0], [2, 2]),
    );
    expect(
      fillCellSelection({ bottom: 6, right: 6 })(
        commandH.view.state,
        commandH.view.dispatch,
      ),
    ).toBe(true);
    expect(commandH.view.state.doc.toJSON()).toEqual(h.view.state.doc.toJSON());
  });

  it('rebuilds copied colwidth from target column widths (0 for unspecified, null when all zero)', () => {
    const d = colwidthRebuildDoc();
    const h = createHarness(d, cellSelection(d, [0, 0], [0, 0]));
    // Source is the colspan-2 P cell at (0,0); target is 4x2 (2x2 repeats).
    const ok = fillCellSelection({ bottom: 2, right: 4 })(
      h.view.state,
      h.view.dispatch,
    );
    expect(ok).toBe(true);
    const signatures = distinctCellSignatures(h.view.state.doc);
    const byOrigin = new Map(signatures.map((s) => [`${s.t}:${s.l}`, s]));
    // Block (0,0): covers columns 0-1, both unspecified -> null.
    expect(byOrigin.get('0:0')?.cw).toBeNull();
    // Block (0,1): covers columns 2-3 with old widths [40, unspecified] -> [40, 0].
    expect(byOrigin.get('0:2')?.cw).toEqual([40, 0]);
    // Second repeated row block (source height 1).
    expect(byOrigin.get('1:0')?.cw).toBeNull();
    expect(byOrigin.get('1:2')?.cw).toEqual([40, 0]);
    const map = TableMap.get(findTable(h.view.state.doc)!.table);
    expect(map.problems).toBeNull();
  });

  it('preserves reversed anchor/head direction in the final selection', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [1, 1], [0, 0]));
    const ok = fillCellSelection({ bottom: 4, right: 4 })(
      h.view.state,
      h.view.dispatch,
    );
    expect(ok).toBe(true);
    const selection = h.view.state.selection as CellSelection;
    expect(selection).toBeInstanceOf(CellSelection);
    // Original anchor was the bottom-right source cell -> target bottom-right.
    expect(selection.$anchorCell.pos).toBe(
      cellDocPos(h.view.state.doc, 3, 3).pos,
    );
    // Original head was the top-left source cell -> target top-left.
    expect(selection.$headCell.pos).toBe(
      cellDocPos(h.view.state.doc, 0, 0).pos,
    );
  });

  it('keeps the drag alive when a paragraph is inserted before the table and commits fresh content', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const preview = previewOf(h);

    startDrag(h, 3, 3);
    expect(h.transactions).toHaveLength(0);

    insertParagraphBeforeTable(h.view);
    expect(h.transactions).toHaveLength(1);
    // Preview and dragging state follow the transaction.
    expect(preview.style.display).toBe('block');
    expect(
      h.container
        .querySelector('.table-fill-overlay')!
        .classList.contains('is-dragging'),
    ).toBe(true);
    // The source selection was mapped to the shifted document.
    const mapped = cellSelection(h.view.state.doc, [0, 0], [1, 1]);
    expect((h.view.state.selection as CellSelection).eq(mapped)).toBe(true);

    releaseAt(h, 3, 3);
    expect(h.transactions).toHaveLength(2);
    expect(h.view.state.doc.firstChild?.type.name).toBe('paragraph');
    expect(h.view.state.doc.firstChild?.textContent).toBe('INSERTED');
    expect(textGrid(h.view.state.doc)).toEqual([
      ['00', '01', '00', '01'],
      ['10', '11', '10', '11'],
      ['00', '01', '00', '01'],
      ['10', '11', '10', '11'],
    ]);
    const selection = h.view.state.selection as CellSelection;
    expect(selection).toBeInstanceOf(CellSelection);
    const location = findTable(h.view.state.doc)!;
    const rect = TableMap.get(location.table).rectBetween(
      selection.$anchorCell.pos - selection.$anchorCell.start(-1),
      selection.$headCell.pos - selection.$headCell.start(-1),
    );
    expect(rect).toEqual({ left: 0, top: 0, right: 4, bottom: 4 });
  });

  it('cancels the drag when source cell attributes change and allows a new fill', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const preview = previewOf(h);
    const overlay = h.container.querySelector('.table-fill-overlay')!;

    startDrag(h, 3, 3);
    const anchor = cellDocPos(h.view.state.doc, 0, 0);
    const anchorCell = h.view.state.doc.nodeAt(anchor.pos)!;
    h.view.dispatch(
      h.view.state.tr.setNodeMarkup(anchor.pos, null, {
        ...anchorCell.attrs,
        tone: 'mutated',
      }),
    );

    expect(h.transactions).toHaveLength(1); // only the source mutation
    expect(preview.style.display).toBe('none');
    expect(overlay.classList.contains('is-dragging')).toBe(false);
    // No fill was written: the destination cell still has its original text.
    expect(textGrid(h.view.state.doc)[3][3]).toBe('33');

    // A new gesture can start immediately and reads the changed source.
    startDrag(h, 3, 3);
    releaseAt(h, 3, 3);
    expect(h.transactions).toHaveLength(2);
    const filledMap = TableMap.get(findTable(h.view.state.doc)!.table);
    const filledTable = findTable(h.view.state.doc)!.table;
    expect(
      (filledTable.nodeAt(filledMap.map[0 * 4 + 2])!.attrs as { tone: string })
        .tone,
    ).toBe('mutated');
    expect(textGrid(h.view.state.doc)).toEqual([
      ['00', '01', '00', '01'],
      ['10', '11', '10', '11'],
      ['00', '01', '00', '01'],
      ['10', '11', '10', '11'],
    ]);
  });

  it('cancels the drag when the target endpoint row is deleted', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const preview = previewOf(h);

    startDrag(h, 3, 3);
    deleteLastTableRow(h.view);

    expect(h.transactions).toHaveLength(1); // only the row deletion
    expect(preview.style.display).toBe('none');
    const map = TableMap.get(findTable(h.view.state.doc)!.table);
    expect(map.height).toBe(3);
    // The pending fill never overwrote anything.
    expect(textGrid(h.view.state.doc)[2][3]).toBe('23');
  });

  it('cancels on Escape and restores the mapped starting selection', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const preview = previewOf(h);
    const overlay = h.container.querySelector('.table-fill-overlay')!;

    startDrag(h, 3, 3);
    // A concurrent insertion shifts document positions; the session follows.
    insertParagraphBeforeTable(h.view, 'ESC');
    expect(preview.style.display).toBe('block');

    keyEvent(h.view.dom, 'Escape');
    expect(preview.style.display).toBe('none');
    expect(overlay.classList.contains('is-dragging')).toBe(false);
    // Only the insertion transaction happened; Escape restored the
    // already-mapped starting CellSelection (no extra write needed).
    expect(h.transactions).toHaveLength(1);
    expect(h.view.state.doc.firstChild?.textContent).toBe('ESC');

    const restored = h.view.state.selection as CellSelection;
    expect(restored).toBeInstanceOf(CellSelection);
    expect(restored.eq(cellSelection(h.view.state.doc, [0, 0], [1, 1]))).toBe(
      true,
    );
    // The handle is still available for the next operation.
    expect(handleOf(h).style.display).not.toBe('none');
  });

  it('cancels on window blur without changing the document', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const preview = previewOf(h);

    startDrag(h, 3, 3);
    window.dispatchEvent(new Event('blur'));

    expect(preview.style.display).toBe('none');
    expect(h.transactions).toHaveLength(0);
    expect(h.view.state.selection).toBeInstanceOf(CellSelection);
    expect(textGrid(h.view.state.doc)[3][3]).toBe('33');
  });

  it('cancels when the editor becomes read-only and works again after re-enabling', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const preview = previewOf(h);

    startDrag(h, 3, 3);
    h.view.setProps({ editable: () => false });
    expect(h.view.editable).toBe(false);
    expect(preview.style.display).toBe('none');
    expect(h.transactions).toHaveLength(0);

    h.view.setProps({ editable: () => true });
    startDrag(h, 3, 3);
    releaseAt(h, 3, 3);
    expect(h.transactions).toHaveLength(1);
    expect(textGrid(h.view.state.doc)[0]).toEqual(['00', '01', '00', '01']);
  });

  it('removes the handle and listeners when the view is destroyed mid-drag', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const overlay = h.container.querySelector('.table-fill-overlay')!;
    expect(overlay.isConnected).toBe(true);

    startDrag(h, 3, 3);
    expect(overlay.isConnected).toBe(true);

    expect(() => {
      h.view.destroy();
      h.container.remove();
    }).not.toThrow();
    expect(overlay.isConnected).toBe(false);

    // Stale window events must not touch the destroyed controller.
    expect(() => {
      mouseEvent(window, 'mousemove', 10, 10);
      mouseEvent(window, 'mouseup', 10, 10);
      window.dispatchEvent(new Event('blur'));
      keyEvent(window, 'Escape');
    }).not.toThrow();
  });

  it('isolates drags between two editors on the same page', () => {
    const d1 = grid4Doc();
    const d2 = grid4Doc();
    const h1 = createHarness(d1, cellSelection(d1, [0, 0], [1, 1]));
    const h2 = createHarness(d2, cellSelection(d2, [0, 0], [1, 1]));
    const preview1 = previewOf(h1);
    const preview2 = previewOf(h2);

    // Start a drag in editor 1 only.
    mouseEvent(handleOf(h1), 'mousedown', center(0, 0).x, center(0, 0).y);
    moveTo(h1, 3, 3);
    expect(preview1.style.display).toBe('block');
    expect(preview2.style.display).toBe('none');
    expect(h1.transactions).toHaveLength(0);
    expect(h2.transactions).toHaveLength(0);

    // Release in editor 1: only editor 1 fills.
    releaseAt(h1, 3, 3);
    expect(h1.transactions).toHaveLength(1);
    expect(h2.transactions).toHaveLength(0);
    expect(textGrid(h1.view.state.doc)[0]).toEqual(['00', '01', '00', '01']);
    expect(textGrid(h2.view.state.doc)[3]).toEqual(['30', '31', '32', '33']);

    // Editor 2 can start its own gesture immediately.
    mouseEvent(handleOf(h2), 'mousedown', center(0, 0).x, center(0, 0).y);
    moveTo(h2, 3, 3);
    expect(preview2.style.display).toBe('block');
    expect(preview1.style.display).toBe('none');
    releaseAt(h2, 3, 3);
    expect(h2.transactions).toHaveLength(1);
    expect(textGrid(h2.view.state.doc)[0]).toEqual(['00', '01', '00', '01']);
    // Editor 1 was not taken over by editor 2's drag.
    expect(h1.transactions).toHaveLength(1);
    expect(textGrid(h1.view.state.doc)[3]).toEqual(['10', '11', '10', '11']);
  });

  it('cancels when the mouse is released outside the table', () => {
    const d = grid4Doc();
    const h = createHarness(d, cellSelection(d, [0, 0], [1, 1]));
    const preview = previewOf(h);

    startDrag(h, 3, 3);
    expect(preview.style.display).toBe('block');
    releaseAtCoords(h, -400, -400);
    expect(preview.style.display).toBe('none');
    expect(h.transactions).toHaveLength(0);
    expect(textGrid(h.view.state.doc)[3][3]).toBe('33');

    // A subsequent valid drag still works.
    startDrag(h, 3, 3);
    releaseAt(h, 3, 3);
    expect(h.transactions).toHaveLength(1);
  });
});
