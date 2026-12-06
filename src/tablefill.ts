// This module implements a fill handle for cell selections. Given a
// rectangular CellSelection (the "source block"), the handle drawn at
// its bottom-right corner lets the user drag a target rectangle that is
// an integer number of source blocks wide and tall. While dragging only
// a DOM preview is shown; releasing the mouse runs the public
// {@link fillCellSelection} command, which repeats the source cells
// (content, marks, embedded nodes, header type and custom attributes)
// periodically over the target rectangle in a single transaction.

import type { Node as ProseNode, ResolvedPos } from 'prosemirror-model';
import { Fragment, Slice } from 'prosemirror-model';
import type {
  Command,
  EditorState,
  PluginView,
  Transaction,
} from 'prosemirror-state';
import { Plugin, PluginKey } from 'prosemirror-state';
import type { EditorView } from 'prosemirror-view';

import { CellSelection } from './cellselection';
import type { Rect } from './tablemap';
import { TableMap } from './tablemap';
import type { CellAttrs } from './util';
import { cellAround } from './util';

/**
 * Half-open logical-grid bounds for the rectangle to fill. The top-left
 * corner is always the top-left corner of the current CellSelection's
 * source rectangle.
 *
 * @public
 */
export interface FillCellSelectionTarget {
  /**
   * The exclusive bottom bound (the logical row index just below the
   * target rectangle).
   */
  bottom: number;
  /**
   * The exclusive right bound (the logical column index just to the
   * right of the target rectangle).
   */
  right: number;
}

/**
 * Options for {@link tableFillHandle}.
 *
 * @public
 */
export interface TableFillHandleOptions {
  /**
   * An extra CSS class added to the draggable handle element. The
   * default class is `table-fill-handle`.
   */
  handleClassName?: string;
  /**
   * An extra CSS class added to the drag preview element. The default
   * class is `table-fill-preview`.
   */
  previewClassName?: string;
}

/**
 * Plugin key for the {@link tableFillHandle} plugin. The drag session
 * itself is held by the plugin's {@link PluginView}, so no plugin state
 * is exposed here.
 *
 * @public
 */
export const tableFillHandleKey = new PluginKey<null>('tableFillHandle');

type CornerAlignment = {
  left: boolean;
  right: boolean;
  top: boolean;
  bottom: boolean;
};

interface PatternCell {
  node: ProseNode;
  relLeft: number;
  relTop: number;
  colspan: number;
  rowspan: number;
}

interface SourceInfo {
  table: ProseNode;
  tableStart: number;
  map: TableMap;
  rect: Rect;
  width: number;
  height: number;
  pattern: PatternCell[];
  signature: string;
  anchorAlign: CornerAlignment;
  headAlign: CornerAlignment;
  anchorIsHead: boolean;
}

interface ResolvedFill {
  source: SourceInfo;
  targetRect: Rect;
  columnWidths: number[];
}

interface DragSession {
  source: SourceInfo;
  candidate: FillCellSelectionTarget;
  onMove: (event: MouseEvent) => void;
  onUp: (event: MouseEvent) => void;
  onKeyDown: (event: KeyboardEvent) => void;
  onBlur: () => void;
}

type CancelReason =
  'escape' | 'blur' | 'readonly' | 'source-changed' | 'target-invalid';

// The fill command and the drag controller share all validation and
// construction logic below so that the mouse gesture and the menu entry
// can never diverge.

/**
 * Create a command that fills the current CellSelection with a periodic
 * repetition of its source rectangle, extending it to the half-open
 * logical-grid bounds `target.bottom` / `target.right`.
 *
 * The target rectangle must contain the source rectangle and its width
 * and height must be integer multiples of the source width and height.
 * Neither the source rectangle nor the target boundary may cut through
 * a merged (rowspan/colspan) cell, and the target must stay inside the
 * table grid. Any violation makes the command return `false` without
 * dispatching a transaction.
 *
 * The copied cells keep the source cells' content, marks, embedded
 * nodes, header/body type and custom attributes. Their `colwidth`
 * attribute is rebuilt from the old widths of the target columns they
 * cover: unspecified columns contribute `0`, and when every width is
 * `0` the resulting `colwidth` is `null`.
 *
 * On success a single transaction is dispatched which replaces the
 * target cells and selects the whole target rectangle, preserving the
 * original anchor/head orientation.
 *
 * @public
 */
export function fillCellSelection(target: FillCellSelectionTarget): Command {
  return (state, dispatch) => {
    const tr = buildFillTransaction(state, target);
    if (!tr) return false;
    if (dispatch) dispatch(tr);
    return true;
  };
}

/**
 * Create the fill-handle plugin. When the editor's selection is a
 * {@link CellSelection}, a small draggable handle is shown at the
 * bottom-right corner of the selected rectangle. Dragging it right,
 * down or diagonally shows a preview of the periodically repeated
 * fill; releasing the mouse submits the result through
 * {@link fillCellSelection}. The plugin only manipulates DOM while a
 * drag is in progress and never dispatches transactions for preview
 * updates.
 *
 * @public
 */
export function tableFillHandle(options: TableFillHandleOptions = {}): Plugin {
  return new Plugin({
    key: tableFillHandleKey,
    view(view: EditorView): PluginView {
      return new FillHandleController(view, options);
    },
  });
}

function rectEquals(a: Rect, b: Rect): boolean {
  return (
    a.left === b.left &&
    a.top === b.top &&
    a.right === b.right &&
    a.bottom === b.bottom
  );
}

// True when a merged cell crosses one of the four outer edges of the
// rectangle. This is the same invariant `mergeCells` uses to decide
// whether a selection can be merged.
function rectCrossesMergedCells(map: TableMap, rect: Rect): boolean {
  const { width } = map;
  let indexTop = rect.top * width + rect.left;
  let indexLeft = indexTop;
  let indexBottom = (rect.bottom - 1) * width + rect.left;
  let indexRight = indexTop + (rect.right - rect.left - 1);
  for (let i = rect.top; i < rect.bottom; i++) {
    if (
      (rect.left > 0 && map.map[indexLeft] == map.map[indexLeft - 1]) ||
      (rect.right < width && map.map[indexRight] == map.map[indexRight + 1])
    )
      return true;
    indexLeft += width;
    indexRight += width;
  }
  for (let i = rect.left; i < rect.right; i++) {
    if (
      (rect.top > 0 && map.map[indexTop] == map.map[indexTop - width]) ||
      (rect.bottom < map.height &&
        map.map[indexBottom] == map.map[indexBottom + width])
    )
      return true;
    indexTop++;
    indexBottom++;
  }
  return false;
}

function alignmentOf(cellRect: Rect, rect: Rect): CornerAlignment {
  return {
    left: cellRect.left === rect.left,
    right: cellRect.right === rect.right,
    top: cellRect.top === rect.top,
    bottom: cellRect.bottom === rect.bottom,
  };
}

// Read and validate the source block represented by the current
// CellSelection. Returns null when there is no usable source rectangle.
function readSource(state: EditorState): SourceInfo | null {
  const selection = state.selection;
  if (!(selection instanceof CellSelection)) return null;
  const $anchorCell = selection.$anchorCell;
  const $headCell = selection.$headCell;
  const table = $anchorCell.node(-1);
  if (!table || table.type.spec.tableRole !== 'table') return null;
  const tableStart = $anchorCell.start(-1);
  const map = TableMap.get(table);

  const anchorRel = $anchorCell.pos - tableStart;
  const headRel = $headCell.pos - tableStart;
  let anchorRect: Rect;
  let headRect: Rect;
  let rect: Rect;
  try {
    anchorRect = map.findCell(anchorRel);
    headRect = map.findCell(headRel);
    rect = map.rectBetween(anchorRel, headRel);
  } catch {
    return null;
  }

  const width = rect.right - rect.left;
  const height = rect.bottom - rect.top;
  if (
    width <= 0 ||
    height <= 0 ||
    rect.left < 0 ||
    rect.top < 0 ||
    rect.right > map.width ||
    rect.bottom > map.height
  ) {
    return null;
  }
  // The source block must be tiled by whole cells; a merged cell may
  // live inside the block (and is part of the repeating pattern), but
  // it must not cross the block's outer edges.
  if (rectCrossesMergedCells(map, rect)) return null;

  const pattern: PatternCell[] = new Array<PatternCell>(width * height);
  const distinct: PatternCell[] = [];
  const seenPositions = new Set<number>();
  for (let row = 0; row < height; row++) {
    for (let col = 0; col < width; col++) {
      const index = (rect.top + row) * map.width + (rect.left + col);
      const pos = map.map[index];
      const cell = table.nodeAt(pos);
      if (!cell) return null;
      const cellRect = map.findCell(pos);
      const entry: PatternCell = {
        node: cell,
        relLeft: cellRect.left - rect.left,
        relTop: cellRect.top - rect.top,
        colspan: cell.attrs.colspan as number,
        rowspan: cell.attrs.rowspan as number,
      };
      if (
        entry.relLeft < 0 ||
        entry.relTop < 0 ||
        entry.relLeft + entry.colspan > width ||
        entry.relTop + entry.rowspan > height
      ) {
        return null;
      }
      pattern[row * width + col] = entry;
      if (!seenPositions.has(pos)) {
        seenPositions.add(pos);
        distinct.push(entry);
      }
    }
  }

  const signature = JSON.stringify(
    distinct.map((entry) => entry.node.toJSON() as unknown),
  );

  return {
    table,
    tableStart,
    map,
    rect,
    width,
    height,
    pattern,
    signature,
    anchorAlign: alignmentOf(anchorRect, rect),
    headAlign: alignmentOf(headRect, rect),
    anchorIsHead: $anchorCell.pos === $headCell.pos,
  };
}

// Effective currently-specified width of one logical column, read from
// the first cell covering it that carries a positive colwidth entry.
function readColumnWidth(map: TableMap, table: ProseNode, col: number): number {
  for (let row = 0; row < map.height; row++) {
    const pos = map.map[row * map.width + col];
    const cell = table.nodeAt(pos);
    if (!cell) continue;
    const cellRect = map.findCell(pos);
    const offset = col - cellRect.left;
    const colwidth = (cell.attrs as CellAttrs).colwidth;
    const width = colwidth && colwidth[offset];
    if (typeof width === 'number' && Number.isFinite(width) && width > 0) {
      return width;
    }
  }
  return 0;
}

function resolveTarget(
  state: EditorState,
  target: FillCellSelectionTarget,
): ResolvedFill | null {
  const source = readSource(state);
  if (!source) return null;
  const { bottom, right } = target;
  if (
    typeof bottom !== 'number' ||
    typeof right !== 'number' ||
    !Number.isInteger(bottom) ||
    !Number.isInteger(right) ||
    bottom < 0 ||
    right < 0
  ) {
    return null;
  }

  const { rect, width: sourceWidth, height: sourceHeight, map } = source;
  const targetRect: Rect = { left: rect.left, top: rect.top, right, bottom };
  const targetWidth = right - rect.left;
  const targetHeight = bottom - rect.top;

  // The target must contain the source block (same top-left corner).
  if (targetWidth < sourceWidth || targetHeight < sourceHeight) return null;
  // Both dimensions must be exact integer multiples of the source.
  if (targetWidth % sourceWidth !== 0 || targetHeight % sourceHeight !== 0) {
    return null;
  }
  const repeatX = targetWidth / sourceWidth;
  const repeatY = targetHeight / sourceHeight;
  if (repeatX < 1 || repeatY < 1) return null;
  // Never add rows or columns: the target must fit the existing grid.
  if (right > map.width || bottom > map.height) return null;
  // The target boundary must not cut through an existing merged cell.
  if (rectCrossesMergedCells(map, targetRect)) return null;

  const columnWidths: number[] = [];
  for (let col = rect.left; col < right; col++) {
    columnWidths.push(readColumnWidth(map, source.table, col));
  }
  return { source, targetRect, columnWidths };
}

// Create a copy of a pattern cell with its colwidth rebuilt from the
// old widths of the target columns it will cover. `widthOffset` is the
// index of the cell's first target column within `columnWidths`.
function copyPatternCell(
  patternCell: PatternCell,
  columnWidths: number[],
  widthOffset: number,
): ProseNode {
  const rebuiltWidths: number[] = [];
  for (let j = 0; j < patternCell.colspan; j++) {
    rebuiltWidths.push(columnWidths[widthOffset + j] ?? 0);
  }
  const colwidth = rebuiltWidths.some((width) => width > 0)
    ? rebuiltWidths
    : null;
  const attrs: CellAttrs = {
    ...(patternCell.node.attrs as CellAttrs),
    colwidth,
  };
  return patternCell.node.type.create(attrs, patternCell.node.content);
}

function cornerSlot(
  rect: Rect,
  alignment: CornerAlignment,
): { row: number; col: number } {
  return {
    row: alignment.bottom ? rect.bottom - 1 : rect.top,
    col: alignment.right ? rect.right - 1 : rect.left,
  };
}

function selectionForRect(
  doc: ProseNode,
  tableStart: number,
  map: TableMap,
  rect: Rect,
  anchorAlignment: CornerAlignment,
  headAlignment: CornerAlignment,
): CellSelection | null {
  const anchorSlot = cornerSlot(rect, anchorAlignment);
  const headSlot = cornerSlot(rect, headAlignment);
  try {
    return new CellSelection(
      doc.resolve(
        tableStart + map.map[anchorSlot.row * map.width + anchorSlot.col],
      ),
      doc.resolve(
        tableStart + map.map[headSlot.row * map.width + headSlot.col],
      ),
    );
  } catch {
    return null;
  }
}

function buildFillTransaction(
  state: EditorState,
  target: FillCellSelectionTarget,
): Transaction | null {
  const resolved = resolveTarget(state, target);
  if (!resolved) return null;
  const { source, targetRect, columnWidths } = resolved;
  const {
    table,
    tableStart,
    map,
    rect,
    width: sourceWidth,
    height: sourceHeight,
    pattern,
  } = source;

  const tr = state.tr;

  // Build one new row fragment per target row. Cells are emitted only at
  // the origin of each periodic copy; rowspan/colspan spans make the
  // cursor skip the slots they cover, exactly as in the table grid.
  const rowFragments: Fragment[] = [];
  for (let row = rect.top; row < targetRect.bottom; row++) {
    const cells: ProseNode[] = [];
    let col = rect.left;
    while (col < targetRect.right) {
      const sourceRow = (row - rect.top) % sourceHeight;
      const sourceCol = (col - rect.left) % sourceWidth;
      const patternCell = pattern[sourceRow * sourceWidth + sourceCol];
      const blockRow = Math.floor((row - rect.top) / sourceHeight);
      const blockCol = Math.floor((col - rect.left) / sourceWidth);
      const originRow = rect.top + blockRow * sourceHeight + patternCell.relTop;
      const originCol =
        rect.left + blockCol * sourceWidth + patternCell.relLeft;
      if (row === originRow && col === originCol) {
        const widthOffset = blockCol * sourceWidth + patternCell.relLeft;
        cells.push(copyPatternCell(patternCell, columnWidths, widthOffset));
      }
      col += patternCell.colspan;
    }
    rowFragments.push(Fragment.from(cells));
  }

  // Replace the covered segment of every target row. Endpoints are
  // taken from the original map and mapped through the steps added so
  // far, mirroring the proven row replacement in `insertCells`.
  for (let i = 0; i < rowFragments.length; i++) {
    const row = rect.top + i;
    const fromTablePos = map.positionAt(row, rect.left, table);
    const toTablePos = map.positionAt(row, targetRect.right, table);
    const from = tr.mapping.map(tableStart + fromTablePos);
    const to = tr.mapping.map(tableStart + toTablePos);
    tr.replace(from, to, new Slice(rowFragments[i], 0, 0));
  }

  // Select the whole target. Map the original anchor/head corner
  // orientation onto the corresponding corners of the target so that
  // a selection originally dragged up-left keeps its direction.
  const newTable = tr.doc.nodeAt(tableStart - 1);
  if (!newTable) return null;
  const newMap = TableMap.get(newTable);
  const anchorAlignment: CornerAlignment = source.anchorIsHead
    ? { left: true, top: true, right: false, bottom: false }
    : source.anchorAlign;
  const headAlignment: CornerAlignment = source.anchorIsHead
    ? { left: false, top: false, right: true, bottom: true }
    : source.headAlign;
  const selection = selectionForRect(
    tr.doc,
    tableStart,
    newMap,
    targetRect,
    anchorAlignment,
    headAlignment,
  );
  if (!selection) return null;
  tr.setSelection(selection);
  return tr;
}

function cellAtCoords(
  view: EditorView,
  x: number,
  y: number,
): ResolvedPos | null {
  const coords = view.posAtCoords({ left: x, top: y });
  if (!coords) return null;
  const { inside, pos } = coords;
  return (
    (inside >= 0 && cellAround(view.state.doc.resolve(inside))) ||
    cellAround(view.state.doc.resolve(pos))
  );
}

function candidateFromCell(
  source: SourceInfo,
  $cell: ResolvedPos,
): FillCellSelectionTarget | null {
  const table = $cell.node(-1);
  if (!table || table.type.spec.tableRole !== 'table') return null;
  if ($cell.start(-1) !== source.tableStart) return null;
  const map = TableMap.get(table);
  let cellRect: Rect;
  try {
    cellRect = map.findCell($cell.pos - source.tableStart);
  } catch {
    return null;
  }
  // Snap to the smallest multiple block boundary that contains the
  // logical slot (or merged-cell far edge) under the pointer.
  const hoverCol = cellRect.right - 1;
  const hoverRow = cellRect.bottom - 1;
  const repeatX = Math.max(
    1,
    Math.floor((hoverCol - source.rect.left) / source.width) + 1,
  );
  const repeatY = Math.max(
    1,
    Math.floor((hoverRow - source.rect.top) / source.height) + 1,
  );
  return {
    right: source.rect.left + repeatX * source.width,
    bottom: source.rect.top + repeatY * source.height,
  };
}

function cellElementAt(
  view: EditorView,
  cellDocPos: number,
): HTMLElement | null {
  let dom: Node | null = null;
  let offset = 0;
  try {
    const at = view.domAtPos(cellDocPos);
    dom = at.node;
    offset = at.offset;
  } catch {
    return null;
  }
  if (dom.nodeType !== Node.ELEMENT_NODE) return null;
  const element = dom as HTMLElement;
  const child = element.childNodes[offset];
  if (child && child.nodeType === Node.ELEMENT_NODE) {
    const childElement = child as HTMLElement;
    if (isCellElement(childElement)) return childElement;
  }
  return isCellElement(element) ? element : null;
}

function isCellElement(element: Element): boolean {
  return element.nodeName === 'TD' || element.nodeName === 'TH';
}

// Per-view controller owning the handle and preview DOM and the active
// drag session. One instance exists per editor that includes the plugin,
// so two editors on the same page never share drag state.
class FillHandleController implements PluginView {
  private readonly view: EditorView;
  private readonly handleClassName: string;
  private readonly previewClassName: string;
  private readonly win: Window;
  private readonly overlay: HTMLDivElement;
  private readonly handle: HTMLDivElement;
  private readonly preview: HTMLDivElement;
  private session: DragSession | null = null;
  private destroyed = false;

  private readonly onScrollOrResize = (): void => {
    this.positionHandle();
  };

  constructor(view: EditorView, options: TableFillHandleOptions) {
    this.view = view;
    this.handleClassName = options.handleClassName ?? '';
    this.previewClassName = options.previewClassName ?? '';
    const doc = view.dom.ownerDocument;
    this.win = doc.defaultView ?? window;

    this.overlay = doc.createElement('div');
    this.overlay.className = 'table-fill-overlay';

    this.preview = doc.createElement('div');
    this.preview.className = ['table-fill-preview', this.previewClassName]
      .filter(Boolean)
      .join(' ');
    this.preview.style.display = 'none';

    this.handle = doc.createElement('div');
    this.handle.className = ['table-fill-handle', this.handleClassName]
      .filter(Boolean)
      .join(' ');
    this.handle.setAttribute('aria-label', 'Drag to fill selected cells');
    this.handle.setAttribute('title', 'Drag to fill cells');

    this.overlay.appendChild(this.preview);
    this.overlay.appendChild(this.handle);
    const mount = view.dom.parentNode ?? doc.body;
    mount.appendChild(this.overlay);

    this.handle.addEventListener('mousedown', this.handleMouseDown);
    this.win.addEventListener('scroll', this.onScrollOrResize, true);
    this.win.addEventListener('resize', this.onScrollOrResize);
    this.positionHandle();
  }

  update(view: EditorView): void {
    if (this.destroyed || view !== this.view) return;
    if (this.session) this.trackSession();
    this.positionHandle();
  }

  destroy(): void {
    if (this.destroyed) return;
    this.destroyed = true;
    if (this.session) this.teardownSession(this.session);
    this.session = null;
    this.handle.removeEventListener('mousedown', this.handleMouseDown);
    this.win.removeEventListener('scroll', this.onScrollOrResize, true);
    this.win.removeEventListener('resize', this.onScrollOrResize);
    this.overlay.remove();
  }

  private handleMouseDown = (event: MouseEvent): void => {
    if (this.destroyed || this.session) return;
    if (event.button !== 0) return;
    if (!this.view.editable) return;
    const source = readSource(this.view.state);
    if (!source) return;

    event.preventDefault();
    event.stopPropagation();

    const session: DragSession = {
      source,
      candidate: { bottom: source.rect.bottom, right: source.rect.right },
      onMove: () => {},
      onUp: () => {},
      onKeyDown: () => {},
      onBlur: () => {},
    };
    session.onMove = (moveEvent) => this.handleMove(moveEvent, session);
    session.onUp = (upEvent) => this.handleUp(upEvent, session);
    session.onKeyDown = (keyEvent) => this.handleKeyDown(keyEvent, session);
    session.onBlur = () => this.cancelSession(session, 'blur');

    this.session = session;
    this.overlay.classList.add('is-dragging');
    this.handle.classList.add('table-fill-handle-active');
    this.win.addEventListener('mousemove', session.onMove);
    this.win.addEventListener('mouseup', session.onUp);
    this.win.addEventListener('keydown', session.onKeyDown);
    this.win.addEventListener('blur', session.onBlur);

    this.positionHandle();
    this.renderPreview(session);
  };

  private handleMove(event: MouseEvent, session: DragSession): void {
    if (this.session !== session || this.destroyed) return;
    const $cell = cellAtCoords(this.view, event.clientX, event.clientY);
    if ($cell) {
      const candidate = candidateFromCell(session.source, $cell);
      if (candidate) session.candidate = candidate;
    }
    this.renderPreview(session);
  }

  private handleUp(event: MouseEvent, session: DragSession): void {
    if (this.session !== session) return;
    const $cell = cellAtCoords(this.view, event.clientX, event.clientY);
    const releaseCandidate = $cell
      ? candidateFromCell(session.source, $cell)
      : null;

    // Always tear the gesture down before dispatching so the resulting
    // state update only refreshes the resting handle.
    this.session = null;
    this.teardownSession(session);

    // Releasing outside the table (or over a position that no longer
    // resolves to the source table) cancels the gesture.
    if (!releaseCandidate) {
      this.positionHandle();
      return;
    }
    session.candidate = releaseCandidate;
    const candidate = session.candidate;
    const isIdentity =
      candidate.bottom === session.source.rect.bottom &&
      candidate.right === session.source.rect.right;

    // Releasing back over the source block is a no-op gesture.
    if (isIdentity) return;

    // The handle submits through the same public command as the menu.
    const accepted = fillCellSelection(candidate)(
      this.view.state,
      this.view.dispatch,
      this.view,
    );
    if (!accepted) {
      // Validation failed (boundary cuts a merge, out of grid, ...).
      // No transaction was dispatched; the handle stays available.
      this.positionHandle();
    }
  }

  private handleKeyDown(event: KeyboardEvent, session: DragSession): void {
    if (event.key !== 'Escape') return;
    event.preventDefault();
    this.cancelSession(session, 'escape');
  }

  // Re-validate the live session after every incoming transaction so
  // that concurrent edits can never be written from a stale snapshot.
  private trackSession(): void {
    const session = this.session;
    if (!session || this.destroyed) return;
    if (!this.view.editable) {
      this.cancelSession(session, 'readonly');
      return;
    }
    const source = readSource(this.view.state);
    if (
      !source ||
      !rectEquals(source.rect, session.source.rect) ||
      source.signature !== session.source.signature
    ) {
      this.cancelSession(session, 'source-changed');
      return;
    }
    if (!resolveTarget(this.view.state, session.candidate)) {
      this.cancelSession(session, 'target-invalid');
      return;
    }
    session.source = source;
    this.positionHandle();
    this.renderPreview(session);
  }

  private cancelSession(session: DragSession, reason: CancelReason): void {
    if (this.session !== session) return;
    this.session = null;
    this.teardownSession(session);
    if (reason === 'escape') this.restoreStartSelection(session.source);
    this.positionHandle();
  }

  // Escape restores the source CellSelection mapped into the current
  // document. Other cancellation reasons leave the selection untouched.
  private restoreStartSelection(source: SourceInfo): void {
    const state = this.view.state;
    const anchorAlignment: CornerAlignment = source.anchorIsHead
      ? { left: true, top: true, right: false, bottom: false }
      : source.anchorAlign;
    const headAlignment: CornerAlignment = source.anchorIsHead
      ? { left: false, top: false, right: true, bottom: true }
      : source.headAlign;
    const restored = selectionForRect(
      state.doc,
      source.tableStart,
      source.map,
      source.rect,
      anchorAlignment,
      headAlignment,
    );
    if (restored && !restored.eq(state.selection)) {
      this.view.dispatch(state.tr.setSelection(restored));
    }
  }

  private teardownSession(session: DragSession): void {
    this.win.removeEventListener('mousemove', session.onMove);
    this.win.removeEventListener('mouseup', session.onUp);
    this.win.removeEventListener('keydown', session.onKeyDown);
    this.win.removeEventListener('blur', session.onBlur);
    this.overlay.classList.remove('is-dragging');
    this.handle.classList.remove('table-fill-handle-active');
    this.preview.style.display = 'none';
    this.preview.classList.remove(
      'table-fill-preview-valid',
      'table-fill-preview-invalid',
    );
  }

  private cellViewportRect(cellDocPos: number): DOMRect | null {
    const element = cellElementAt(this.view, cellDocPos);
    if (!element) return null;
    return element.getBoundingClientRect();
  }

  private positionHandle(): void {
    if (this.destroyed) return;
    const source = readSource(this.view.state);
    if (!source) {
      this.handle.style.display = 'none';
      return;
    }
    this.handle.style.display = '';
    const index =
      (source.rect.bottom - 1) * source.map.width + (source.rect.right - 1);
    const cellPos = source.tableStart + source.map.map[index];
    const rect = this.cellViewportRect(cellPos);
    if (!rect) return;
    this.handle.style.left = `${rect.right}px`;
    this.handle.style.top = `${rect.bottom}px`;
  }

  private renderPreview(session: DragSession): void {
    const source = session.source;
    const candidate = session.candidate;
    const startIndex = source.rect.top * source.map.width + source.rect.left;
    const startRect = this.cellViewportRect(
      source.tableStart + source.map.map[startIndex],
    );

    let endRect: DOMRect | null = null;
    const endRow = candidate.bottom - 1;
    const endCol = candidate.right - 1;
    if (
      endRow >= source.rect.top &&
      endCol >= source.rect.left &&
      candidate.bottom <= source.map.height &&
      candidate.right <= source.map.width
    ) {
      const endIndex = endRow * source.map.width + endCol;
      endRect = this.cellViewportRect(
        source.tableStart + source.map.map[endIndex],
      );
    }

    if (!startRect || !endRect) {
      this.preview.style.display = 'none';
      return;
    }

    this.preview.style.display = 'block';
    this.preview.style.left = `${startRect.left}px`;
    this.preview.style.top = `${startRect.top}px`;
    this.preview.style.width = `${Math.max(0, endRect.right - startRect.left)}px`;
    this.preview.style.height = `${Math.max(0, endRect.bottom - startRect.top)}px`;

    const valid = resolveTarget(this.view.state, candidate) !== null;
    this.preview.classList.toggle('table-fill-preview-valid', valid);
    this.preview.classList.toggle('table-fill-preview-invalid', !valid);
  }
}
