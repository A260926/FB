import type { Node as ProseNode } from 'prosemirror-model';
import { Schema } from 'prosemirror-model';
import { schema as baseSchema } from 'prosemirror-schema-basic';
import type { Plugin, Transaction } from 'prosemirror-state';
import { EditorState, TextSelection } from 'prosemirror-state';
import { builders } from 'prosemirror-test-builder';
import { EditorView } from 'prosemirror-view';
import { afterEach, describe, expect, it } from 'vitest';

import {
  CellSelection,
  TableMap,
  fillCellSelection,
  tableEditing,
  tableFillHandle,
  tableFillHandleKey,
  tableNodes,
} from '../src';

const schema = new Schema({
  nodes: baseSchema.spec.nodes.append(
    tableNodes({
      tableGroup: 'block',
      cellContent: 'block+',
      cellAttributes: {
        test: { default: 'default' },
      },
    }),
  ),
  marks: baseSchema.spec.marks,
});

const B = builders(schema, {
  p: { nodeType: 'paragraph' },
  tr: { nodeType: 'table_row' },
  td: { nodeType: 'table_cell' },
  th: { nodeType: 'table_header' },
  img: { nodeType: 'image' },
  hr: { nodeType: 'horizontal_rule' },
});

const { doc, table, tr, p, td, th, strong, image, hr } = B;

const HANDLE_SELECTOR = '.table-fill-handle';
const PREVIEW_SELECTOR = '.table-fill-preview';
const INVALID_PREVIEW_SELECTOR = '.table-fill-preview-invalid';

// ---------------------------------------------------------------------------
// Document / position helpers
// ---------------------------------------------------------------------------

function findTable(node: ProseNode): {
  table: ProseNode;
  tablePos: number;
  map: TableMap;
} {
  let found: { table: ProseNode; tablePos: number; map: TableMap } | null =
    null;
  node.descendants((child, pos) => {
    if (child.type.spec.tableRole === 'table' && !found) {
      found = { table: child, tablePos: pos, map: TableMap.get(child) };
      return false;
    }
    return true;
  });
  if (!found) throw new Error('No table in document');
  return found;
}

function cellPosInDoc(docNode: ProseNode, row: number, col: number): number {
  const { tablePos, map } = findTable(docNode);
  return tablePos + 1 + map.map[row * map.width + col];
}

function plainGrid(
  rows: number,
  cols: number,
  text: (r: number, c: number) => string = (r, c) => `c${r}${c}`,
): ProseNode {
  return doc(
    table(
      ...Array.from({ length: rows }, (_, r) =>
        tr(...Array.from({ length: cols }, (_, c) => td(p(text(r, c))))),
      ),
    ),
  );
}

function gridWithSourceA(): ProseNode {
  return doc(
    table(
      tr(td(p('A')), td(p('x')), td(p('x'))),
      tr(td(p('x')), td(p('x')), td(p('x'))),
      tr(td(p('x')), td(p('x')), td(p('x'))),
    ),
  );
}

// 6x4 grid whose top row contains a colspan=2 cell (X) crossing the line
// right=4, so a 2x2 source at (0,0) dragged to {right:4,bottom:2} is
// rejected while {right:2,bottom:4} is a valid vertical repeat.
function crossingDoc(): ProseNode {
  return doc(
    table(
      tr(
        td(p('A')),
        td(p('B')),
        td(p('M')),
        td({ colspan: 2 }, p('X')),
        td(p('Y')),
      ),
      tr(
        td(p('C')),
        td(p('D')),
        td(p('m2')),
        td(p('e3')),
        td(p('e4')),
        td(p('e5')),
      ),
      tr(
        td(p('r20')),
        td(p('r21')),
        td(p('r22')),
        td(p('r23')),
        td(p('r24')),
        td(p('r25')),
      ),
      tr(
        td(p('r30')),
        td(p('r31')),
        td(p('r32')),
        td(p('r33')),
        td(p('r34')),
        td(p('r35')),
      ),
    ),
  );
}

// 4x4 table with a 2x2 merged source cell at the top-left and explicit
// column widths, used for the merged-repeat / colwidth checks.
function mergedWidthDoc(): ProseNode {
  return doc(
    table(
      tr(
        th({ colspan: 2, rowspan: 2, colwidth: [100, 200], test: 'M' }, p('M')),
        td({ colwidth: [300] }, p('b')),
        td({ colwidth: [400] }, p('c')),
      ),
      tr(td({ colwidth: [300] }, p('e')), td({ colwidth: [400] }, p('f'))),
      tr(
        td({ colwidth: [100] }, p('g')),
        td({ colwidth: [200] }, p('h')),
        td({ colwidth: [300] }, p('i')),
        td({ colwidth: [400] }, p('j')),
      ),
      tr(td(p('k')), td(p('l')), td(p('m')), td(p('n'))),
    ),
  );
}

// ---------------------------------------------------------------------------
// Real EditorView harness with happy-dom mouse/keyboard events
// ---------------------------------------------------------------------------

interface HarnessOptions {
  plugins?: Plugin[];
  anchor?: [number, number];
  head?: [number, number];
  selection?: CellSelection | TextSelection;
}

class Harness {
  readonly container: HTMLDivElement;
  readonly view: EditorView;
  readonly writes: Transaction[] = [];
  private destroyed = false;

  constructor(
    readonly docNode: ProseNode,
    options: HarnessOptions = {},
  ) {
    this.container = document.createElement('div');
    document.body.appendChild(this.container);

    let selection = options.selection;
    if (!selection && options.anchor) {
      const anchorPos = cellPosInDoc(
        docNode,
        options.anchor[0],
        options.anchor[1],
      );
      const headPos = options.head
        ? cellPosInDoc(docNode, options.head[0], options.head[1])
        : anchorPos;
      selection = CellSelection.create(docNode, anchorPos, headPos);
    }

    const state = EditorState.create({
      doc: docNode,
      selection,
      plugins: options.plugins ?? [tableFillHandle(), tableEditing()],
    });
    this.view = new EditorView(this.container, { state });

    const rawDispatch = this.view.dispatch.bind(this.view);
    this.view.dispatch = (tr: Transaction) => {
      if (tr.docChanged) this.writes.push(tr);
      rawDispatch(tr);
    };

    harnesses.push(this);
  }

  get tableInfo(): {
    table: ProseNode;
    tablePos: number;
    map: TableMap;
    tableStart: number;
  } {
    const found = findTable(this.view.state.doc);
    return { ...found, tableStart: found.tablePos + 1 };
  }

  cellPos(row: number, col: number): number {
    const { tablePos, map } = findTable(this.view.state.doc);
    return tablePos + 1 + map.map[row * map.width + col];
  }

  cellDom(row: number, col: number): HTMLElement {
    const dom = this.view.nodeDOM(this.cellPos(row, col));
    if (!(dom instanceof HTMLElement)) {
      throw new TypeError(`No DOM cell found at grid position ${row},${col}`);
    }
    return dom;
  }

  cellText(row: number, col: number): string {
    const { table, map } = this.tableInfo;
    return table.nodeAt(map.map[row * map.width + col])?.textContent ?? '';
  }

  cellAttrs(row: number, col: number): Record<string, unknown> {
    const { table, map } = this.tableInfo;
    return table.nodeAt(map.map[row * map.width + col])!.attrs;
  }

  handle(): HTMLElement {
    const el = this.view.dom.querySelector(HANDLE_SELECTOR);
    if (!(el instanceof HTMLElement))
      throw new Error('Fill handle not rendered');
    return el;
  }

  previewCount(): number {
    return this.view.dom.querySelectorAll(PREVIEW_SELECTOR).length;
  }

  invalidPreviewCount(): number {
    return this.view.dom.querySelectorAll(INVALID_PREVIEW_SELECTOR).length;
  }

  session() {
    return tableFillHandleKey.getState(this.view.state)?.session ?? null;
  }

  previewRect() {
    return tableFillHandleKey.getState(this.view.state)?.preview ?? null;
  }

  selectionRect(): {
    left: number;
    top: number;
    right: number;
    bottom: number;
  } {
    const sel = this.view.state.selection;
    if (!(sel instanceof CellSelection))
      throw new Error('Selection is not CellSelection');
    const { tableStart, map } = this.tableInfo;
    return map.rectBetween(
      sel.$anchorCell.pos - tableStart,
      sel.$headCell.pos - tableStart,
    );
  }

  destroy(): void {
    if (this.destroyed) return;
    this.destroyed = true;
    this.view.destroy();
    this.container.remove();
    const i = harnesses.indexOf(this);
    if (i >= 0) harnesses.splice(i, 1);
  }
}

const harnesses: Harness[] = [];

afterEach(() => {
  while (harnesses.length > 0) harnesses.pop()!.destroy();
  document.body.innerHTML = '';
});

// ---------------------------------------------------------------------------
// DOM event helpers
// ---------------------------------------------------------------------------

function sendMouse(
  target: EventTarget,
  type: 'mousedown' | 'mousemove' | 'mouseup',
  init: MouseEventInit = {},
): MouseEvent {
  const event = new MouseEvent(type, {
    bubbles: true,
    cancelable: true,
    view: window,
    button: 0,
    ...init,
  });
  target.dispatchEvent(event);
  return event;
}

function startDrag(h: Harness): void {
  sendMouse(h.handle(), 'mousedown', { clientX: 1, clientY: 1 });
}

function moveTo(
  h: Harness,
  row: number,
  col: number,
  init: MouseEventInit = {},
): void {
  sendMouse(h.cellDom(row, col), 'mousemove', {
    clientX: col * 120 + 12,
    clientY: row * 120 + 12,
    ...init,
  });
}

function releaseAt(
  h: Harness,
  row: number,
  col: number,
  init: MouseEventInit = {},
): void {
  sendMouse(h.cellDom(row, col), 'mouseup', {
    clientX: col * 120 + 12,
    clientY: row * 120 + 12,
    ...init,
  });
}

function releaseOutside(h: Harness): void {
  sendMouse(h.view.dom, 'mouseup', { clientX: 9999, clientY: 9999 });
}

function pressEscape(h: Harness, target: EventTarget = h.view.dom): void {
  target.dispatchEvent(
    new KeyboardEvent('keydown', {
      key: 'Escape',
      bubbles: true,
      cancelable: true,
    }),
  );
}

function blurWindow(): void {
  window.dispatchEvent(new Event('blur'));
}

// Run the public command against a bare state and return the applied state.
function runCommand(
  docNode: ProseNode,
  anchor: [number, number],
  bottom: number,
  right: number,
  head?: [number, number],
  plugins: Plugin[] = [tableEditing()],
): EditorState {
  const anchorPos = cellPosInDoc(docNode, anchor[0], anchor[1]);
  const headPos = head ? cellPosInDoc(docNode, head[0], head[1]) : anchorPos;
  let state = EditorState.create({
    doc: docNode,
    selection: CellSelection.create(docNode, anchorPos, headPos),
    plugins,
  });
  const ok = fillCellSelection({ bottom, right })(state, (tr) => {
    state = state.apply(tr);
  });
  if (!ok)
    throw new Error('fillCellSelection returned false for a valid request');
  return state;
}

// ---------------------------------------------------------------------------
// Public command
// ---------------------------------------------------------------------------

describe('fillCellSelection command', () => {
  it('returns false without dispatch for a non-CellSelection', () => {
    const docNode = plainGrid(2, 2);
    const state = EditorState.create({
      doc: docNode,
      selection: TextSelection.create(docNode, 3),
      plugins: [tableEditing()],
    });
    const dispatched: Transaction[] = [];
    const result = fillCellSelection({ bottom: 2, right: 2 })(state, (tr) =>
      dispatched.push(tr),
    );
    expect(result).toBe(false);
    expect(dispatched).toHaveLength(0);
    expect(state.doc.toJSON()).toEqual(docNode.toJSON());
  });

  it.each([
    ['non-integer bounds', { bottom: 2.5, right: 4 }],
    ['target smaller than source', { bottom: 1, right: 4 }],
    ['width not a multiple', { bottom: 4, right: 3 }],
    ['height not a multiple', { bottom: 3, right: 4 }],
    ['out of table bottom', { bottom: 9, right: 4 }],
    ['out of table right', { bottom: 4, right: 9 }],
    ['missing options', null],
  ])('rejects %s and leaves the document unchanged', (_name, options) => {
    const docNode = plainGrid(4, 4);
    const anchorPos = cellPosInDoc(docNode, 0, 0);
    const headPos = cellPosInDoc(docNode, 1, 1);
    const state = EditorState.create({
      doc: docNode,
      selection: CellSelection.create(docNode, anchorPos, headPos),
      plugins: [tableEditing()],
    });
    const dispatched: Transaction[] = [];
    const result = fillCellSelection(
      options as { bottom: number; right: number },
    )(state, (tr) => dispatched.push(tr));
    expect(result).toBe(false);
    expect(dispatched).toHaveLength(0);
    expect(state.doc.toJSON()).toEqual(docNode.toJSON());
  });

  it('rejects a target whose boundary cuts a merged cell', () => {
    const docNode = crossingDoc();
    const state = EditorState.create({
      doc: docNode,
      selection: CellSelection.create(
        docNode,
        cellPosInDoc(docNode, 0, 0),
        cellPosInDoc(docNode, 1, 1),
      ),
      plugins: [tableEditing()],
    });
    const dispatched: Transaction[] = [];
    const result = fillCellSelection({ bottom: 2, right: 4 })(state, (tr) =>
      dispatched.push(tr),
    );
    expect(result).toBe(false);
    expect(dispatched).toHaveLength(0);
    expect(state.doc.toJSON()).toEqual(docNode.toJSON());
  });

  it('copies content, marks, embedded nodes, header type and custom attributes', () => {
    const sourceCell = th(
      { test: 'special' },
      p('Head ', strong('bold'), image({ src: 'fill.png' })),
      hr(),
    );
    const docNode = doc(
      table(
        tr(sourceCell, td(p('x')), td(p('x'))),
        tr(td(p('x')), td(p('y')), td(p('z'))),
        tr(td(p('x')), td(p('y')), td(p('r2c2'))),
      ),
    );

    const state = runCommand(docNode, [0, 0], 2, 2);
    const { table: filledTable, map } = findTable(state.doc);
    expect(map.problems).toBeNull();

    for (let row = 0; row < 2; row++) {
      for (let col = 0; col < 2; col++) {
        const cell = filledTable.nodeAt(map.map[row * map.width + col])!;
        expect(cell.type.name).toBe('table_header');
        expect(cell.attrs.test).toBe('special');
        expect(cell.content.toJSON()).toEqual(sourceCell.content.toJSON());
      }
    }

    // The source itself is preserved (and now equals its first copy).
    const sourceAfter = filledTable.nodeAt(map.map[0])!;
    expect(sourceAfter.eq(sourceCell)).toBe(true);

    // Outside the target is untouched.
    expect(filledTable.nodeAt(map.map[2 * map.width + 2])?.textContent).toBe(
      'r2c2',
    );
    expect(filledTable.nodeAt(map.map[2 * map.width + 1])?.textContent).toBe(
      'y',
    );

    // The selection covers the whole target with the default direction.
    const sel = state.selection as CellSelection;
    expect(sel).toBeInstanceOf(CellSelection);
    const rect = map.rectBetween(
      sel.$anchorCell.pos - (findTable(state.doc).tablePos + 1),
      sel.$headCell.pos - (findTable(state.doc).tablePos + 1),
    );
    expect(rect).toEqual({ left: 0, top: 0, right: 2, bottom: 2 });
  });

  it('repeats a non-uniform merged block without half spans and rebuilds colwidth', () => {
    const docNode = doc(
      table(
        tr(
          td({ colspan: 2, colwidth: [100, 200] }, p('wide')),
          td({ colwidth: [300] }, p('c2')),
          td({ colwidth: [400] }, p('c3')),
        ),
        tr(
          td({ colwidth: [100] }, p('a')),
          td({ colwidth: [200] }, p('b')),
          td({ colwidth: [300] }, p('d')),
          td({ colwidth: [400] }, p('e')),
        ),
        tr(
          td({ colwidth: [100] }, p('r20')),
          td({ colwidth: [200] }, p('r21')),
          td({ colwidth: [300] }, p('r22')),
          td({ colwidth: [400] }, p('r23')),
        ),
        tr(td(p('r30')), td(p('r31')), td(p('r32')), td(p('r33'))),
      ),
    );
    // Source rectangle {0,0,2,2}: anchor the colspan-2 "wide" cell, head "b".
    // Target repeats the block vertically twice while columns 2-3 stay outside.
    const state = runCommand(docNode, [0, 0], 4, 2, [1, 1]);
    const { table: filledTable, map } = findTable(state.doc);
    expect(map.width).toBe(4);
    expect(map.height).toBe(4);
    expect(map.problems).toBeNull();

    // Each repeated block's top row gets a colspan-2 copy of "wide".
    const wideTop = filledTable.nodeAt(map.map[0])!;
    const wideBottom = filledTable.nodeAt(map.map[2 * map.width])!;
    expect(wideTop.textContent).toBe('wide');
    expect(wideBottom.textContent).toBe('wide');
    expect(wideTop.attrs.colspan).toBe(2);
    expect(wideBottom.attrs.colspan).toBe(2);
    // colwidth rebuilt from the OLD widths of the covered target columns.
    expect(wideTop.attrs.colwidth).toEqual([100, 200]);
    expect(wideBottom.attrs.colwidth).toEqual([100, 200]);

    // Block second rows repeat a/b for every vertical block.
    expect(filledTable.nodeAt(map.map[1 * map.width + 0])?.textContent).toBe(
      'a',
    );
    expect(filledTable.nodeAt(map.map[1 * map.width + 1])?.textContent).toBe(
      'b',
    );
    expect(filledTable.nodeAt(map.map[3 * map.width + 0])?.textContent).toBe(
      'a',
    );
    expect(filledTable.nodeAt(map.map[3 * map.width + 1])?.textContent).toBe(
      'b',
    );

    // Columns outside the target keep their original cells and widths.
    expect(filledTable.nodeAt(map.map[0 * map.width + 2])?.textContent).toBe(
      'c2',
    );
    expect(filledTable.nodeAt(map.map[0 * map.width + 3])?.textContent).toBe(
      'c3',
    );
    expect(filledTable.nodeAt(map.map[2 * map.width + 2])?.textContent).toBe(
      'r22',
    );
    expect(filledTable.nodeAt(map.map[3 * map.width + 3])?.textContent).toBe(
      'r33',
    );
    expect(
      filledTable.nodeAt(map.map[0 * map.width + 2])!.attrs.colwidth,
    ).toEqual([300]);
  });

  it('uses null colwidth when no covered column has an explicit width', () => {
    const docNode = plainGrid(2, 2, () => 's');
    const state = runCommand(docNode, [0, 0], 2, 2);
    const { table, map } = findTable(state.doc);
    for (let i = 0; i < map.map.length; i++) {
      const pos = map.map[i];
      const cell = table.nodeAt(pos)!;
      expect(cell.attrs.colwidth).toBeNull();
    }
  });

  it('preserves reversed anchor/head direction in the final selection', () => {
    const docNode = plainGrid(4, 4);
    // Anchor at bottom-right of the 2x2 source, head at top-left.
    const state = runCommand(docNode, [1, 1], 4, 4, [0, 0]);
    const sel = state.selection as CellSelection;
    const { tablePos, map } = findTable(state.doc);
    const tableStart = tablePos + 1;
    expect(sel.$anchorCell.pos - tableStart).toBe(map.map[3 * map.width + 3]);
    expect(sel.$headCell.pos - tableStart).toBe(map.map[0]);
    const rect = map.rectBetween(
      sel.$anchorCell.pos - tableStart,
      sel.$headCell.pos - tableStart,
    );
    expect(rect).toEqual({ left: 0, top: 0, right: 4, bottom: 4 });
  });
});

// ---------------------------------------------------------------------------
// Plugin + real EditorView drag interaction
// ---------------------------------------------------------------------------

describe('tableFillHandle plugin', () => {
  it('renders a real handle and previews; writes nothing during drag and once on release', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    const handle = h.handle();
    expect(handle).toBeInstanceOf(HTMLElement);
    // The handle is anchored at the bottom-right corner of the source cell.
    expect(handle.parentElement).toBe(h.cellDom(0, 0));

    startDrag(h);
    expect(h.session()).not.toBeNull();

    moveTo(h, 1, 1);
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 2, bottom: 2 });
    expect(h.previewCount()).toBe(4);
    // The preview is real DOM decorations inside the editor.
    expect(
      h.view.dom.querySelectorAll(`${PREVIEW_SELECTOR}.table-fill-preview`)
        .length,
    ).toBe(4);

    moveTo(h, 2, 2);
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 3, bottom: 3 });
    expect(h.previewCount()).toBe(9);
    expect(h.writes).toHaveLength(0);

    releaseAt(h, 2, 2);

    // Exactly one document transaction, containing a single step.
    expect(h.writes).toHaveLength(1);
    expect(h.writes[0].steps).toHaveLength(1);
    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);

    const { table, map } = h.tableInfo;
    expect(map.problems).toBeNull();
    for (let row = 0; row < 3; row++) {
      for (let col = 0; col < 3; col++) {
        expect(table.nodeAt(map.map[row * 3 + col])?.textContent).toBe('A');
      }
    }

    // The selection covers the whole target.
    expect(h.selectionRect()).toEqual({ left: 0, top: 0, right: 3, bottom: 3 });
    const sel = h.view.state.selection as CellSelection;
    const { tableStart } = h.tableInfo;
    expect(sel.$anchorCell.pos - tableStart).toBe(map.map[0]);
    expect(sel.$headCell.pos - tableStart).toBe(map.map[8]);

    // The handle moved to the new selection's bottom-right corner and the
    // next drag can start immediately.
    expect(h.handle().parentElement).toBe(h.cellDom(2, 2));

    // The drag result is identical to calling the public command directly.
    const manual = runCommand(initial, [0, 0], 3, 3);
    expect(h.view.state.doc.toJSON()).toEqual(manual.doc.toJSON());
    expect(h.view.state.selection.toJSON()).toEqual(manual.selection.toJSON());
  });

  it('repeats merged cells in both axes with rebuilt colwidth through a drag and matches the command', () => {
    const initial = mergedWidthDoc();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 3, 3); // pointer on the bottom-right normal cell -> target 4x4
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 4, bottom: 4 });
    expect(h.writes).toHaveLength(0);

    releaseAt(h, 3, 3);
    expect(h.writes).toHaveLength(1);

    const { table, map } = h.tableInfo;
    expect(map.width).toBe(4);
    expect(map.height).toBe(4);
    expect(map.problems).toBeNull();

    // Four 2x2 merged blocks, each carrying the old widths of its columns.
    const topLeft = table.nodeAt(map.map[0])!;
    const topRight = table.nodeAt(map.map[2])!;
    const bottomLeft = table.nodeAt(map.map[2 * map.width])!;
    const bottomRight = table.nodeAt(map.map[3 * map.width + 2])!;
    expect(topLeft.attrs).toMatchObject({
      colspan: 2,
      rowspan: 2,
      colwidth: [100, 200],
      test: 'M',
    });
    expect(topRight.attrs).toMatchObject({
      colspan: 2,
      rowspan: 2,
      colwidth: [300, 400],
      test: 'M',
    });
    expect(bottomLeft.attrs).toMatchObject({
      colspan: 2,
      rowspan: 2,
      colwidth: [100, 200],
    });
    expect(bottomRight.attrs).toMatchObject({
      colspan: 2,
      rowspan: 2,
      colwidth: [300, 400],
    });
    for (const cell of [topLeft, topRight, bottomLeft, bottomRight]) {
      expect(cell.textContent).toBe('M');
    }

    // The drag produces exactly the same document/selection as the command.
    const manual = runCommand(initial, [0, 0], 4, 4);
    expect(h.view.state.doc.toJSON()).toEqual(manual.doc.toJSON());
    expect(h.view.state.selection.toJSON()).toEqual(manual.selection.toJSON());
  });

  it('rejects a drag whose target cuts merged cells, then retries successfully', () => {
    const initial = crossingDoc();
    const h = new Harness(initial, { anchor: [0, 0], head: [1, 1] });

    // First attempt: target {0,0,4,2} crosses the colspan-2 X cell.
    startDrag(h);
    moveTo(h, 1, 3);
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 4, bottom: 2 });
    expect(h.invalidPreviewCount()).toBeGreaterThan(0);
    expect(h.writes).toHaveLength(0);

    releaseAt(h, 1, 3);
    expect(h.writes).toHaveLength(0);
    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);
    expect(h.view.state.doc.toJSON()).toEqual(initial.toJSON());

    // Retry with a valid vertical repeat {0,0,2,4}.
    startDrag(h);
    moveTo(h, 3, 1);
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 2, bottom: 4 });
    expect(h.invalidPreviewCount()).toBe(0);
    releaseAt(h, 3, 1);

    expect(h.writes).toHaveLength(1);
    expect(h.tableInfo.map.problems).toBeNull();
    // Rows 2 and 3, columns 0-1 now repeat the source block [A B / C D].
    expect(h.cellText(2, 0)).toBe('A');
    expect(h.cellText(2, 1)).toBe('B');
    expect(h.cellText(3, 0)).toBe('C');
    expect(h.cellText(3, 1)).toBe('D');
    // The crossing merged cell outside the target is untouched.
    const { table, map } = h.tableInfo;
    const xCell = table.nodeAt(map.map[0 * map.width + 3])!;
    expect(xCell.textContent).toBe('X');
    expect(xCell.attrs.colspan).toBe(2);
    // Columns 2+ of the first rows are untouched.
    expect(h.cellText(0, 2)).toBe('M');
    expect(h.cellText(1, 2)).toBe('m2');
  });

  it('keeps the preview and source selection in sync when a paragraph is inserted before the table', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewCount()).toBe(9);

    // An external transaction inserts a paragraph before the table.
    h.view.dispatch(h.view.state.tr.insert(0, p('before')));
    h.writes.length = 0;

    // The drag survives: session and preview grid are intact, and the
    // CellSelection was mapped to its new document position.
    expect(h.session()).not.toBeNull();
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 3, bottom: 3 });
    expect(h.previewCount()).toBe(9);
    const sel = h.view.state.selection as CellSelection;
    expect(sel).toBeInstanceOf(CellSelection);
    expect(sel.$anchorCell.pos).toBe(10); // original pos 2 + 8 (paragraph nodeSize)

    // The handle/preview DOM still belongs to the shifted table.
    expect(h.handle().isConnected).toBe(true);

    releaseAt(h, 2, 2);
    expect(h.writes).toHaveLength(1);
    const { table, map } = h.tableInfo;
    expect(map.problems).toBeNull();
    for (let row = 0; row < 3; row++) {
      for (let col = 0; col < 3; col++) {
        expect(table.nodeAt(map.map[row * 3 + col])?.textContent).toBe('A');
      }
    }
    expect(h.view.state.doc.firstChild?.textContent).toBe('before');
  });

  it('cancels the drag when a source cell attribute is changed mid-drag', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewCount()).toBe(9);

    const { table, map, tableStart } = h.tableInfo;
    const sourcePos = tableStart + map.map[0];
    const sourceCell = table.nodeAt(map.map[0])!;
    h.view.dispatch(
      h.view.state.tr.setNodeMarkup(sourcePos, null, {
        ...sourceCell.attrs,
        test: 'mutated',
      }),
    );
    h.writes.length = 0;

    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);

    // A later mouseup must not write from the stale snapshot.
    sendMouse(h.cellDom(2, 2), 'mouseup');
    expect(h.writes).toHaveLength(0);
    expect(h.cellText(0, 0)).toBe('A');
  });

  it('cancels the drag when source cell content is edited mid-drag', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);

    // Insert "Z" before the source paragraph's "A" at doc position 4.
    h.view.dispatch(h.view.state.tr.insertText('Z', 4, 4));
    h.writes.length = 0;

    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);
    sendMouse(h.cellDom(2, 2), 'mouseup');
    expect(h.writes).toHaveLength(0);
    expect(h.cellText(0, 0)).toBe('ZA');
  });

  it('cancels the drag when the target endpoint row is deleted', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 3, bottom: 3 });

    // Delete the last table row (which contains the target endpoint).
    const { tablePos, table } = h.tableInfo;
    const row2 = table.child(2);
    let rowStart = tablePos + 1;
    for (let r = 0; r < 2; r++) rowStart += table.child(r).nodeSize;
    h.view.dispatch(h.view.state.tr.delete(rowStart, rowStart + row2.nodeSize));
    h.writes.length = 0;

    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);

    sendMouse(h.cellDom(0, 0), 'mouseup');
    expect(h.writes).toHaveLength(0);
    expect(h.tableInfo.map.height).toBe(2);
    // No fill happened: remaining cells still hold their original text.
    expect(h.cellText(0, 0)).toBe('A');
    expect(h.cellText(1, 2)).toBe('x');
  });

  it('cancels on Escape and restores the mapped starting selection', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewCount()).toBe(9);
    const docBefore: unknown = h.view.state.doc.toJSON();

    pressEscape(h);

    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);
    expect(h.view.state.doc.toJSON()).toEqual(docBefore);
    const sel = h.view.state.selection;
    expect(sel).toBeInstanceOf(CellSelection);
    expect((sel as CellSelection).toJSON()).toEqual({
      type: 'cell',
      anchor: 2,
      head: 2,
    });

    // After cancel the handle is still usable for a fresh drag.
    startDrag(h);
    moveTo(h, 1, 0);
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 1, bottom: 2 });
    releaseAt(h, 1, 0);
    expect(h.writes).toHaveLength(1);
    expect(h.cellText(1, 0)).toBe('A');
  });

  it('restores the mapped source selection after Escape following a table-before insert', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    h.view.dispatch(h.view.state.tr.insert(0, p('before')));

    pressEscape(h);
    const sel = h.view.state.selection as CellSelection;
    expect(sel).toBeInstanceOf(CellSelection);
    // The starting cell moved from doc pos 2 to 10 with the inserted paragraph.
    expect(sel.$anchorCell.pos).toBe(10);
    expect(sel.$headCell.pos).toBe(10);
    expect(h.previewCount()).toBe(0);
  });

  it('does not overwrite an editor-owned new selection during Escape cleanup', () => {
    const initial = doc(
      p('outside paragraph'),
      table(
        tr(td(p('A')), td(p('x')), td(p('x'))),
        tr(td(p('x')), td(p('x')), td(p('x'))),
        tr(td(p('x')), td(p('x')), td(p('x'))),
      ),
    );
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);

    // An external transaction replaces the selection with a text selection
    // in the paragraph before the table.
    const paraPos = 1; // doc(paragraph): paragraph starts at 0, text at 1
    h.view.dispatch(
      h.view.state.tr.setSelection(
        TextSelection.create(h.view.state.doc, paraPos),
      ),
    );
    expect(h.session()).toBeNull();

    // Escape must not restore the old CellSelection over the new one.
    pressEscape(h);
    expect(h.view.state.selection).toBeInstanceOf(TextSelection);
    expect((h.view.state.selection as TextSelection).head).toBe(paraPos);
  });

  it('cancels on window blur without writing', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewCount()).toBe(9);

    blurWindow();

    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);
    expect(h.writes).toHaveLength(0);

    sendMouse(h.cellDom(2, 2), 'mouseup');
    expect(h.writes).toHaveLength(0);
    expect(h.cellText(2, 2)).toBe('x');
  });

  it('cancels when the editor switches to read-only', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewCount()).toBe(9);

    h.view.setProps({ ...h.view.props, editable: () => false });
    expect(h.view.editable).toBe(false);

    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);

    sendMouse(h.cellDom(2, 2), 'mouseup');
    expect(h.writes).toHaveLength(0);
  });

  it('removes the handle and listeners when the view is destroyed', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewCount()).toBe(9);

    expect(() => h.destroy()).not.toThrow();
    expect(h.container.querySelector(HANDLE_SELECTOR)).toBeNull();
    // Lingering events on the shared window/document must not touch the
    // destroyed editor.
    expect(() => {
      window.dispatchEvent(new MouseEvent('mousemove', { bubbles: true }));
      window.dispatchEvent(new MouseEvent('mouseup', { bubbles: true }));
      window.dispatchEvent(new Event('blur'));
    }).not.toThrow();
    expect(h.writes).toHaveLength(0);
  });

  it('isolates drags between two editors on the same page', () => {
    const docA = gridWithSourceA();
    const docB = doc(
      table(
        tr(td(p('B')), td(p('x')), td(p('x'))),
        tr(td(p('x')), td(p('x')), td(p('x'))),
        tr(td(p('x')), td(p('x')), td(p('x'))),
      ),
    );
    const a = new Harness(docA, { anchor: [0, 0] });
    const b = new Harness(docB, { anchor: [0, 0] });

    startDrag(a);
    moveTo(a, 2, 2);
    expect(a.previewCount()).toBe(9);
    expect(a.session()).not.toBeNull();
    // Editor B has no drag and no preview.
    expect(b.session()).toBeNull();
    expect(b.previewCount()).toBe(0);
    expect(b.writes).toHaveLength(0);

    // A mousemove targeting B's table while A is dragging is ignored by A.
    sendMouse(b.cellDom(2, 2), 'mousemove', { clientX: 500, clientY: 500 });
    expect(a.previewRect()).toEqual({ left: 0, top: 0, right: 3, bottom: 3 });
    expect(a.previewCount()).toBe(9);

    releaseAt(a, 2, 2);
    expect(a.writes).toHaveLength(1);
    expect(b.writes).toHaveLength(0);
    expect(a.cellText(2, 2)).toBe('A');
    expect(b.cellText(2, 2)).toBe('x');
    expect(b.cellText(0, 0)).toBe('B');

    // B can start and complete its own drag immediately afterwards.
    startDrag(b);
    moveTo(b, 2, 2);
    expect(b.previewCount()).toBe(9);
    releaseAt(b, 2, 2);
    expect(b.writes).toHaveLength(1);
    expect(b.cellText(2, 2)).toBe('B');
    // A is unaffected by B's drag.
    expect(a.cellText(0, 0)).toBe('A');
    expect(a.writes).toHaveLength(1);
  });

  it('cancels a drag released outside the table', () => {
    const initial = doc(
      p('before table'),
      table(
        tr(td(p('A')), td(p('x')), td(p('x'))),
        tr(td(p('x')), td(p('x')), td(p('x'))),
        tr(td(p('x')), td(p('x')), td(p('x'))),
      ),
    );
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewCount()).toBe(9);

    releaseOutside(h);
    expect(h.session()).toBeNull();
    expect(h.previewCount()).toBe(0);
    expect(h.writes).toHaveLength(0);
    expect(h.cellText(0, 0)).toBe('A');
  });

  it('does not write when released back over the source region', () => {
    const initial = gridWithSourceA();
    const h = new Harness(initial, { anchor: [0, 0] });

    startDrag(h);
    moveTo(h, 2, 2);
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 3, bottom: 3 });
    // Drag back onto the source cell: snapped candidate is the source itself.
    moveTo(h, 0, 0);
    expect(h.previewRect()).toEqual({ left: 0, top: 0, right: 1, bottom: 1 });
    releaseAt(h, 0, 0);
    expect(h.writes).toHaveLength(0);
    expect(h.session()).toBeNull();
    expect(h.view.state.doc.toJSON()).toEqual(initial.toJSON());
  });
});
