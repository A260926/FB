// Fill handle for CellSelection.
//
// The plugin draws a small handle at the bottom-right corner of a cell
// selection. Dragging it right, down or diagonally shows a snapped preview
// rectangle. The source rectangle (the original CellSelection) stays in
// place as the top-left block of the target. On release the drag goes
// through the public `fillCellSelection` command, which repeats the source
// block (content, marks, embedded nodes, header type and attributes) in a
// two-dimensional periodic tiling.

import type { Node as ProseNode, ResolvedPos } from 'prosemirror-model';
import { Fragment } from 'prosemirror-model';
import type {
  Command,
  EditorState,
  PluginView,
  Transaction,
} from 'prosemirror-state';
import { Plugin, PluginKey } from 'prosemirror-state';
import type { EditorView } from 'prosemirror-view';
import { Decoration, DecorationSet } from 'prosemirror-view';

import { CellSelection } from './cellselection';
import type { Rect } from './tablemap';
import { TableMap } from './tablemap';
import type { CellAttrs } from './util';
import { cellAround, inSameTable } from './util';

/**
 * Options for {@link fillCellSelection}.
 *
 * `bottom` and `right` are the half-open lower (row) and right (column)
 * bounds of the target rectangle in the table's logical grid, i.e. the
 * coordinate system used by {@link TableMap} (`map.width` columns and
 * `map.height` rows). The target's top and left bounds are taken from the
 * current `CellSelection` rectangle, which remains the top-left block.
 *
 * @public
 */
export interface FillCellSelectionOptions {
  bottom: number;
  right: number;
}

interface FillSession {
  /** The source rectangle in logical grid coordinates, captured at drag start. */
  source: Rect;
  /** A stable fingerprint of the source block's cells (type, attrs and content). */
  signature: string;
}

/**
 * Plugin state for {@link tableFillHandle}.
 *
 * @public
 */
export interface TableFillHandleState {
  /** The active drag session, or `null` when no fill drag is in progress. */
  session: FillSession | null;
  /** The currently previewed (snapped) target rectangle, or `null`. */
  preview: Rect | null;
}

type FillMeta =
  | { kind: 'start'; source: Rect; signature: string }
  | { kind: 'preview'; rect: Rect | null }
  | { kind: 'cancel' };

/**
 * Plugin key used to store the fill-handle drag state.
 *
 * @public
 */
export const tableFillHandleKey = new PluginKey<TableFillHandleState>(
  'tableFillHandle',
);

const HANDLE_CLASS = 'table-fill-handle';
const PREVIEW_CLASS = 'table-fill-preview';
const PREVIEW_INVALID_CLASS = 'table-fill-preview-invalid';

function emptyState(): TableFillHandleState {
  return { session: null, preview: null };
}

function rectsEqual(a: Rect, b: Rect): boolean {
  return (
    a.left === b.left &&
    a.top === b.top &&
    a.right === b.right &&
    a.bottom === b.bottom
  );
}

// Whether any merged cell crosses one of the rectangle's four border lines.
// Such a rectangle would cut through a rowspan/colspan and cannot be filled
// without splitting cells (which this feature never does).
function rectCrossesCells(map: TableMap, rect: Rect): boolean {
  const { width, height, map: grid } = map;
  let indexLeft = rect.top * width + rect.left;
  let indexRight = indexLeft + (rect.right - rect.left - 1);
  let indexTop = rect.top * width + rect.left;
  let indexBottom = (rect.bottom - 1) * width + rect.left;

  for (let row = rect.top; row < rect.bottom; row++) {
    if (
      (rect.left > 0 && grid[indexLeft] == grid[indexLeft - 1]) ||
      (rect.right < width && grid[indexRight] == grid[indexRight + 1])
    ) {
      return true;
    }
    indexLeft += width;
    indexRight += width;
  }
  for (let col = rect.left; col < rect.right; col++) {
    if (
      (rect.top > 0 && grid[indexTop] == grid[indexTop - width]) ||
      (rect.bottom < height && grid[indexBottom] == grid[indexBottom + width])
    ) {
      return true;
    }
    indexTop++;
    indexBottom++;
  }
  return false;
}

// Resolve the per-grid-column width currently specified on the old table.
// A column without an explicit colwidth contributes 0.
function columnWidthsOf(map: TableMap, table: ProseNode): number[] {
  const widths = new Array<number>(map.width).fill(0);
  const seen = new Set<number>();
  for (const pos of map.map) {
    if (seen.has(pos)) continue;
    seen.add(pos);
    const cell = table.nodeAt(pos);
    if (!cell) continue;
    const colwidth = (cell.attrs as CellAttrs).colwidth;
    if (!colwidth) continue;
    const rect = map.findCell(pos);
    for (let j = 0; j < cell.attrs.colspan && j < colwidth.length; j++) {
      const width = colwidth[j];
      const col = rect.left + j;
      if (width > 0 && col >= 0 && col < map.width && widths[col] === 0) {
        widths[col] = width;
      }
    }
  }
  return widths;
}

// Fingerprint the cells that make up the source rectangle. ProseMirror
// nodes are immutable, but an external transaction can replace the table
// with edited cells; comparing this signature at commit/cancel time makes
// sure a drag never writes from a stale snapshot.
function sourceSignature(
  table: ProseNode,
  map: TableMap,
  source: Rect,
): string {
  const parts: unknown[] = [];
  for (const pos of map.cellsInRect(source)) {
    const cell = table.nodeAt(pos);
    if (!cell) {
      parts.push({ missing: pos });
    } else {
      parts.push({
        type: cell.type.name,
        attrs: cell.attrs,
        content: cell.content.toJSON() as unknown,
      });
    }
  }
  return JSON.stringify(parts);
}

interface SelectionGeometry {
  table: ProseNode;
  tableStart: number;
  map: TableMap;
  selection: CellSelection;
  source: Rect;
}

function selectionGeometry(state: EditorState): SelectionGeometry | null {
  const selection = state.selection;
  if (!(selection instanceof CellSelection)) return null;
  const $anchorCell = selection.$anchorCell;
  const table = $anchorCell.node(-1);
  if (!table || table.type.spec.tableRole !== 'table') return null;
  const tableStart = $anchorCell.start(-1);
  const map = TableMap.get(table);
  let source: Rect;
  try {
    source = map.rectBetween(
      $anchorCell.pos - tableStart,
      selection.$headCell.pos - tableStart,
    );
  } catch {
    return null;
  }
  return { table, tableStart, map, selection, source };
}

interface FillPlan {
  table: ProseNode;
  tableStart: number;
  map: TableMap;
  selection: CellSelection;
  source: Rect;
  target: Rect;
  kx: number;
  ky: number;
  /** Physical source cells starting on each source grid row, in grid order. */
  sourceRows: ProseNode[][];
  /** Old explicit width for every grid column of the table (0 when unspecified). */
  columnWidths: number[];
}

// Validate a fill request against the current state and build the immutable
// plan used to construct the transaction. Returns null for every invalid
// request (non-CellSelection, bad bounds, out of table, wrong grid or a
// rectangle that cuts merged cells).
function createFillPlan(
  state: EditorState,
  options: FillCellSelectionOptions | null | undefined,
): FillPlan | null {
  if (
    !options ||
    !Number.isInteger(options.bottom) ||
    !Number.isInteger(options.right)
  ) {
    return null;
  }

  const geo = selectionGeometry(state);
  if (!geo) return null;
  const { table, tableStart, map, selection, source } = geo;

  const stepW = source.right - source.left;
  const stepH = source.bottom - source.top;
  if (stepW <= 0 || stepH <= 0) return null;

  const target: Rect = {
    left: source.left,
    top: source.top,
    right: options.right,
    bottom: options.bottom,
  };

  // The target must contain the original region (which stays the top-left
  // block) and its dimensions must be integer multiples of the source's.
  if (target.right < source.right || target.bottom < source.bottom) {
    return null;
  }
  const targetW = target.right - source.left;
  const targetH = target.bottom - source.top;
  if (targetW <= 0 || targetH <= 0) return null;
  if (targetW % stepW !== 0 || targetH % stepH !== 0) return null;

  // Stay inside the existing table grid: filling never adds rows/columns.
  if (target.right > map.width || target.bottom > map.height) return null;

  // A structurally broken grid cannot be filled safely. Column-width
  // mismatches are handled explicitly when rebuilding colwidths.
  if (map.problems?.some((problem) => problem.type !== 'colwidth mismatch')) {
    return null;
  }

  // Neither the source nor the target boundary may cut a merged cell.
  if (rectCrossesCells(map, source) || rectCrossesCells(map, target)) {
    return null;
  }

  const sourceRows = extractSourceRows(table, map, source);
  if (!sourceRows || sourceRows.length !== stepH) return null;

  return {
    table,
    tableStart,
    map,
    selection,
    source,
    target,
    kx: targetW / stepW,
    ky: targetH / stepH,
    sourceRows,
    columnWidths: columnWidthsOf(map, table),
  };
}

// Collect the physical cells that start on each row of the source
// rectangle. Rows fully covered by a rowspan from an earlier source row
// legitimately yield an empty list.
function extractSourceRows(
  table: ProseNode,
  map: TableMap,
  source: Rect,
): ProseNode[][] | null {
  const rows: { cell: ProseNode; left: number }[][] = Array.from(
    { length: source.bottom - source.top },
    () => [],
  );
  const seen = new Set<number>();
  for (const pos of map.cellsInRect(source)) {
    if (seen.has(pos)) continue;
    seen.add(pos);
    const cell = table.nodeAt(pos);
    if (!cell) return null;
    const rect = map.findCell(pos);
    const rowIndex = rect.top - source.top;
    if (rowIndex < 0 || rowIndex >= rows.length) return null;
    rows[rowIndex].push({ cell, left: rect.left });
  }
  return rows.map((row) =>
    row.sort((a, b) => a.left - b.left).map((entry) => entry.cell),
  );
}

function allZero(widths: number[]): boolean {
  return widths.every((width) => width === 0);
}

// Build the new table node: rows outside the target are reused unchanged;
// target rows keep their left/right outside cells and get the periodic
// tiling of the source block in between.
function buildFilledTable(plan: FillPlan): ProseNode {
  const { table, map, source, target, kx, sourceRows, columnWidths } = plan;
  const stepW = source.right - source.left;
  const stepH = source.bottom - source.top;

  // Map every live cell node to its (first) map position so the physical
  // children of a row can be classified by their grid rectangle.
  const nodePositions = new Map<ProseNode, number>();
  for (const pos of map.map) {
    const cell = table.nodeAt(pos);
    if (cell && !nodePositions.has(cell)) nodePositions.set(cell, pos);
  }

  const newRows: ProseNode[] = [];
  for (let row = 0; row < map.height; row++) {
    const originalRow = table.child(row);
    if (row < target.top || row >= target.bottom) {
      newRows.push(originalRow);
      continue;
    }

    const leftCells: ProseNode[] = [];
    const rightCells: ProseNode[] = [];
    for (let i = 0; i < originalRow.childCount; i++) {
      const cell = originalRow.child(i);
      const pos = nodePositions.get(cell);
      if (pos == null) {
        leftCells.push(cell);
        continue;
      }
      const rect = map.findCell(pos);
      if (rect.right <= target.left) leftCells.push(cell);
      else if (rect.left >= target.right) rightCells.push(cell);
      // Cells inside the target are replaced by the tiled source block.
    }

    const tiledCells: ProseNode[] = [];
    const sourceRowIndex = (row - target.top) % stepH;
    const sourceRowCells = sourceRows[sourceRowIndex] ?? [];
    for (let blockX = 0; blockX < kx; blockX++) {
      for (const sourceCell of sourceRowCells) {
        const sourcePos = nodePositions.get(sourceCell);
        const sourceRect = sourcePos == null ? null : map.findCell(sourcePos);
        const localLeft = sourceRect ? sourceRect.left - source.left : 0;
        const colspan = (sourceCell.attrs as CellAttrs).colspan;

        // Rebuild colwidth from the OLD widths of the target columns this
        // copy covers. Unsatisfied columns are 0; an all-zero array becomes
        // null so the column keeps using its default/min width.
        const colwidth: number[] = [];
        for (let j = 0; j < colspan; j++) {
          const targetCol = target.left + blockX * stepW + localLeft + j;
          colwidth.push(columnWidths[targetCol] ?? 0);
        }
        const attrs: CellAttrs = {
          ...(sourceCell.attrs as CellAttrs),
          colwidth: allZero(colwidth) ? null : colwidth,
        };
        tiledCells.push(sourceCell.type.create(attrs, sourceCell.content));
      }
    }

    newRows.push(
      originalRow.type.create(
        null,
        Fragment.from([...leftCells, ...tiledCells, ...rightCells]),
      ),
    );
  }

  return table.type.create(null, Fragment.from(newRows));
}

interface GridSlot {
  row: number;
  col: number;
}

// Decide which corner of the target the original anchor/head direction
// maps to. The target always starts at the source's top-left, so the anchor
// keeps the same horizontal/vertical side it had within the source block,
// and the new head is placed at the opposite corner.
function directionSlots(plan: FillPlan): { anchor: GridSlot; head: GridSlot } {
  const { map, tableStart, source, target, selection } = plan;
  const anchorRect = map.findCell(selection.$anchorCell.pos - tableStart);
  const headRect = map.findCell(selection.$headCell.pos - tableStart);

  const anchorVertical = edgeSign(
    anchorRect.top,
    anchorRect.bottom,
    source.top,
    source.bottom,
    headRect.top,
  );
  const anchorHorizontal = edgeSign(
    anchorRect.left,
    anchorRect.right,
    source.left,
    source.right,
    headRect.left,
  );

  const anchor: GridSlot = {
    row: anchorVertical === -1 ? target.top : target.bottom - 1,
    col: anchorHorizontal === -1 ? target.left : target.right - 1,
  };
  const head: GridSlot = {
    row: anchorVertical === -1 ? target.bottom - 1 : target.top,
    col: anchorHorizontal === -1 ? target.right - 1 : target.left,
  };
  return { anchor, head };
}

// -1 means the cell sits on the start (top/left) edge of the source
// rectangle, 1 the end (bottom/right) edge.
function edgeSign(
  start: number,
  end: number,
  rectStart: number,
  rectEnd: number,
  otherStart: number,
): -1 | 1 {
  const touchesStart = start === rectStart;
  const touchesEnd = end === rectEnd;
  if (touchesStart && !touchesEnd) return -1;
  if (touchesEnd && !touchesStart) return 1;
  if (touchesStart && touchesEnd) {
    // The cell spans the whole axis (e.g. a single selected merged cell).
    return otherStart >= start ? -1 : 1;
  }
  return start <= otherStart ? -1 : 1;
}

function applyFillTransaction(tr: Transaction, plan: FillPlan): void {
  const newTable = buildFilledTable(plan);
  const tableDocPos = plan.tableStart - 1;

  // One replacement step swaps the whole table node; everything outside
  // the target reuses the original row/cell nodes.
  tr.replaceWith(tableDocPos, tableDocPos + plan.table.nodeSize, newTable);

  const rebuiltTable = tr.doc.nodeAt(tableDocPos);
  if (!rebuiltTable) {
    throw new RangeError('Fill handle: table disappeared while filling');
  }
  const newMap = TableMap.get(rebuiltTable);
  const newTableStart = tableDocPos + 1;
  const { anchor, head } = directionSlots(plan);

  const anchorPos =
    newTableStart + newMap.map[anchor.row * newMap.width + anchor.col];
  const headPos =
    newTableStart + newMap.map[head.row * newMap.width + head.col];

  tr.setSelection(
    new CellSelection(tr.doc.resolve(anchorPos), tr.doc.resolve(headPos)),
  );
}

/**
 * Command that fills the current {@link CellSelection} rectangle by
 * periodically repeating its cells over the target rectangle given by
 * `{ bottom, right }`.
 *
 * The target's top/left bounds are the current selection rectangle's
 * top/left (the source stays the top-left block). `bottom` and `right`
 * are the half-open bounds in logical grid coordinates. The target must
 * contain the source and both its width and height must be integer
 * multiples of the source's width and height. The source and target
 * boundaries must not cut merged cells, and the target must stay inside
 * the table.
 *
 * The source block's cells are repeated in a two-dimensional cycle,
 * copying content, marks, embedded nodes, cell type (`td`/`th`) and all
 * custom attributes. Column widths stay attached to the grid columns;
 * copied cells get a `colwidth` array rebuilt from the old widths of the
 * columns they cover (0 for unspecified columns, `null` when every entry
 * is 0). The fill is emitted as a single transaction and the resulting
 * selection covers the whole target while preserving the original
 * anchor/head direction.
 *
 * Returns `false` (and leaves the document untouched) when the current
 * selection is not a `CellSelection`, the bounds are invalid, the target
 * is out of table bounds, the grid is broken, or a rectangle cuts a
 * merged cell.
 *
 * @public
 */
export function fillCellSelection(options: FillCellSelectionOptions): Command {
  return (state, dispatch) => {
    const plan = createFillPlan(state, options);
    if (!plan) return false;
    if (dispatch) {
      const tr = state.tr;
      applyFillTransaction(tr, plan);
      dispatch(tr);
    }
    return true;
  };
}

// Snap a raw edge implied by the cell under the pointer to the nearest
// valid multiple of the source block size, clamped to the table grid.
function snapMultiplier(distance: number, step: number, maxK: number): number {
  if (distance <= 0) return 1;
  return Math.min(maxK, Math.max(1, Math.round(distance / step)));
}

function snapTarget(
  map: TableMap,
  source: Rect,
  rawRight: number,
  rawBottom: number,
): Rect | null {
  const stepW = source.right - source.left;
  const stepH = source.bottom - source.top;
  const maxKx = Math.floor((map.width - source.left) / stepW);
  const maxKy = Math.floor((map.height - source.top) / stepH);
  if (maxKx < 1 || maxKy < 1) return null;
  const kx = snapMultiplier(rawRight - source.left, stepW, maxKx);
  const ky = snapMultiplier(rawBottom - source.top, stepH, maxKy);
  return {
    left: source.left,
    top: source.top,
    right: source.left + kx * stepW,
    bottom: source.top + ky * stepH,
  };
}

function domCellAround(
  target: EventTarget | null,
  view: EditorView,
): HTMLElement | null {
  let node: Element | null = target instanceof Element ? target : null;
  for (; node && node !== view.dom; node = node.parentElement) {
    if (node.tagName === 'TD' || node.tagName === 'TH') {
      return node as HTMLElement;
    }
  }
  return null;
}

interface EventCell {
  $cell: ResolvedPos;
  rect: Rect;
}

function cellRectInfo($cell: ResolvedPos): EventCell {
  const table = $cell.node(-1);
  const map = TableMap.get(table);
  const tableStart = $cell.start(-1);
  return { $cell, rect: map.findCell($cell.pos - tableStart) };
}

// Resolve the logical grid rectangle of the cell under the mouse event.
// The event target DOM is used first (deterministic in environments
// without layout); `posAtCoords` is the fallback for real browsers.
function eventCellRect(view: EditorView, event: MouseEvent): EventCell | null {
  const domCell = domCellAround(event.target, view);
  if (domCell && view.dom.contains(domCell)) {
    try {
      const pos = view.posAtDOM(domCell, 0);
      const $cell = cellAround(view.state.doc.resolve(pos));
      if ($cell) return cellRectInfo($cell);
    } catch {
      // Fall through to coordinate-based resolution.
    }
  }
  const coords = view.posAtCoords({
    left: event.clientX,
    top: event.clientY,
  });
  if (coords) {
    const pos = coords.inside >= 0 ? coords.inside : coords.pos;
    const $cell = cellAround(view.state.doc.resolve(pos));
    if ($cell) return cellRectInfo($cell);
  }
  return null;
}

// Per-view controller that owns the temporary drag listeners. A
// WeakMap keeps controllers isolated across editors on the same page.
const controllers = new WeakMap<EditorView, FillHandleController>();

function controllerFor(view: EditorView): FillHandleController | undefined {
  return controllers.get(view);
}

class FillHandleController implements PluginView {
  private moveHandler: EventListener | null = null;
  private upHandler: EventListener | null = null;
  private blurHandler: EventListener | null = null;
  private keyHandler: EventListener | null = null;
  private listenersAttached = false;
  private disposed = false;

  constructor(private readonly view: EditorView) {
    controllers.set(view, this);
  }

  update(): void {
    if (this.disposed) return;
    const pluginState = tableFillHandleKey.getState(this.view.state);
    if (pluginState?.session) {
      // Switching the editor to read-only while dragging cancels the drag.
      if (!this.view.editable) this.cancel(false);
    } else if (this.listenersAttached) {
      // The session was invalidated by an external transaction (source or
      // endpoint changed/deleted, selection replaced, ...). Drop the
      // temporary listeners immediately.
      this.detachListeners();
    }
  }

  destroy(): void {
    this.disposed = true;
    this.detachListeners();
    controllers.delete(this.view);
  }

  // Called from the plugin's mousedown DOM handler when the press lands
  // on a fill handle. Returns true when the event was claimed.
  handleMouseDown(event: MouseEvent): boolean {
    if (this.disposed || !this.view.editable) return false;
    const target = event.target;
    if (!(target instanceof Element) || !target.closest(`.${HANDLE_CLASS}`)) {
      return false;
    }
    if (!this.view.dom.contains(target)) return false;

    const geo = selectionGeometry(this.view.state);
    if (!geo) return false;
    // A source rectangle that cuts merged cells can never be filled.
    if (rectCrossesCells(geo.map, geo.source)) return false;

    const signature = sourceSignature(geo.table, geo.map, geo.source);
    event.preventDefault();

    const tr = this.view.state.tr;
    tr.setMeta(tableFillHandleKey, {
      kind: 'start',
      source: geo.source,
      signature,
    } satisfies FillMeta);
    this.view.dispatch(tr);
    this.attachListeners();
    return true;
  }

  private attachListeners(): void {
    const win = this.view.dom.ownerDocument.defaultView ?? window;
    const root = this.view.root;

    this.moveHandler = (event) => this.handleMove(event as MouseEvent);
    this.upHandler = (event) => this.handleUp(event as MouseEvent);
    this.blurHandler = () => this.cancel(false);
    this.keyHandler = (event) => {
      if ((event as KeyboardEvent).key === 'Escape') this.cancel(true);
    };

    root.addEventListener('mousemove', this.moveHandler);
    root.addEventListener('mouseup', this.upHandler);
    win.addEventListener('blur', this.blurHandler);
    win.addEventListener('keydown', this.keyHandler);
    this.listenersAttached = true;
  }

  private detachListeners(): void {
    const win = this.view.dom.ownerDocument?.defaultView ?? window;
    const root = this.view.root;
    if (this.moveHandler)
      root.removeEventListener('mousemove', this.moveHandler);
    if (this.upHandler) root.removeEventListener('mouseup', this.upHandler);
    if (this.blurHandler) win.removeEventListener('blur', this.blurHandler);
    if (this.keyHandler) win.removeEventListener('keydown', this.keyHandler);
    this.moveHandler = null;
    this.upHandler = null;
    this.blurHandler = null;
    this.keyHandler = null;
    this.listenersAttached = false;
  }

  private currentSession(): FillSession | null {
    return tableFillHandleKey.getState(this.view.state)?.session ?? null;
  }

  private handleMove(event: MouseEvent): void {
    if (this.disposed) return;
    if (!this.view.editable) {
      this.cancel(false);
      return;
    }
    const session = this.currentSession();
    if (!session) {
      this.detachListeners();
      return;
    }

    const info = eventCellRect(this.view, event);
    if (!info) return; // Pointer outside any cell: keep the last preview.
    const geo = selectionGeometry(this.view.state);
    if (!geo || !inSameTable(info.$cell, geo.selection.$anchorCell)) return;

    const candidate = snapTarget(
      geo.map,
      geo.source,
      info.rect.right,
      info.rect.bottom,
    );
    if (!candidate) return;

    const pluginState = tableFillHandleKey.getState(this.view.state);
    if (pluginState?.preview && rectsEqual(pluginState.preview, candidate)) {
      return;
    }
    const tr = this.view.state.tr;
    tr.setMeta(tableFillHandleKey, {
      kind: 'preview',
      rect: candidate,
    } satisfies FillMeta);
    this.view.dispatch(tr);
  }

  private handleUp(event: MouseEvent): void {
    // Remove the temporary listeners before doing anything else so a
    // completion/cancellation can immediately start the next drag.
    this.detachListeners();

    const session = this.currentSession();
    if (!session) return; // Already canceled by a transaction, Escape or blur.

    const info = eventCellRect(this.view, event);
    const candidate = info ? this.resolveCandidate(info) : null;

    if (!candidate || rectsEqual(candidate, session.source)) {
      // Released outside the table or back over the source region:
      // cancel without touching the document.
      this.dispatchCancel();
      return;
    }

    // Commit through the public command so menu and handle share one
    // validated code path and a single document transaction.
    const command = fillCellSelection({
      bottom: candidate.bottom,
      right: candidate.right,
    });
    const ran = command(this.view.state, (tr) => this.view.dispatch(tr));
    if (!ran) {
      // The candidate was rejected (e.g. its boundary cuts a merged cell).
      this.dispatchCancel();
    }
    // On success the fill transaction's state apply clears the session.
  }

  private resolveCandidate(info: EventCell): Rect | null {
    const geo = selectionGeometry(this.view.state);
    if (!geo) return null;
    if (!inSameTable(info.$cell, geo.selection.$anchorCell)) return null;
    return snapTarget(geo.map, geo.source, info.rect.right, info.rect.bottom);
  }

  private dispatchCancel(restoreSelection = false): void {
    const state = this.view.state;
    const pluginState = tableFillHandleKey.getState(state);
    if (!pluginState?.session) return;

    const tr = state.tr;
    tr.setMeta(tableFillHandleKey, { kind: 'cancel' } satisfies FillMeta);
    if (restoreSelection) {
      // Restore the selection mapped through any transactions that landed
      // during the drag. If an external transaction replaced the selection
      // with something else, the reducer already dropped the session and
      // this path is not reached.
      const geo = selectionGeometry(state);
      if (geo && rectsEqual(geo.source, pluginState.session.source)) {
        tr.setSelection(geo.selection);
      }
    }
    this.view.dispatch(tr);
  }

  // Cancel the active drag. `restoreSelection` is used by Escape.
  cancel(restoreSelection: boolean): void {
    if (this.disposed) return;
    this.detachListeners();
    this.dispatchCancel(restoreSelection);
  }
}

function buildHandleDecoration(state: EditorState): Decoration | null {
  const geo = selectionGeometry(state);
  if (!geo) return null;
  const { table, tableStart, map, source } = geo;
  const cornerIndex = (source.bottom - 1) * map.width + (source.right - 1);
  const cornerPos = map.map[cornerIndex];
  const cornerCell = table.nodeAt(cornerPos);
  if (!cornerCell) return null;
  const widgetPos = tableStart + cornerPos + cornerCell.nodeSize - 1;
  return Decoration.widget(
    widgetPos,
    () => {
      const handle = document.createElement('div');
      handle.className = HANDLE_CLASS;
      handle.setAttribute('role', 'button');
      handle.setAttribute('aria-label', 'Drag to fill cells');
      handle.title = 'Drag to fill the selected cells';
      return handle;
    },
    { key: HANDLE_CLASS },
  );
}

function buildPreviewDecorations(state: EditorState): Decoration[] {
  const pluginState = tableFillHandleKey.getState(state);
  const preview = pluginState?.preview;
  if (!preview) return [];
  const geo = selectionGeometry(state);
  if (!geo) return [];
  const { table, tableStart, map } = geo;

  const invalid =
    createFillPlan(state, {
      bottom: preview.bottom,
      right: preview.right,
    }) === null;

  const decorations: Decoration[] = [];
  for (const pos of map.cellsInRect(preview)) {
    const cell = table.nodeAt(pos);
    if (!cell) continue;
    decorations.push(
      Decoration.node(tableStart + pos, tableStart + pos + cell.nodeSize, {
        class: invalid
          ? `${PREVIEW_CLASS} ${PREVIEW_INVALID_CLASS}`
          : PREVIEW_CLASS,
      }),
    );
  }
  return decorations;
}

/**
 * Creates the fill-handle plugin.
 *
 * When the editor selection is a {@link CellSelection}, a draggable handle
 * is drawn at the bottom-right corner of the selected rectangle. Dragging
 * the handle shows a snapped preview without writing to the document;
 * releasing commits the repeat via {@link fillCellSelection}. Concurrent
 * transactions are tracked: if the source rectangle, its cells or the
 * target endpoint become invalid, the drag is canceled instead of
 * writing from a stale snapshot. Escape, window blur, switching the
 * editor to read-only or destroying the view also cancel the drag and
 * remove the preview and temporary listeners.
 *
 * Add this plugin together with {@link tableEditing} (it should come
 * before it in the plugin array so the handle's mousedown takes
 * precedence).
 *
 * @public
 */
export function tableFillHandle(): Plugin<TableFillHandleState> {
  return new Plugin<TableFillHandleState>({
    key: tableFillHandleKey,

    state: {
      init(): TableFillHandleState {
        return emptyState();
      },
      apply(tr, prev): TableFillHandleState {
        const meta = tr.getMeta(tableFillHandleKey) as FillMeta | undefined;
        if (meta) {
          switch (meta.kind) {
            case 'start':
              return {
                session: { source: meta.source, signature: meta.signature },
                preview: null,
              };
            case 'preview':
              return prev.session
                ? { session: prev.session, preview: meta.rect }
                : prev;
            case 'cancel':
              return emptyState();
          }
        }

        if (prev.session && (tr.docChanged || tr.selectionSet)) {
          return revalidateSession(tr.selection, prev);
        }
        return prev;
      },
    },

    props: {
      decorations(state) {
        const decorations: Decoration[] = [];
        const handle = buildHandleDecoration(state);
        if (handle) decorations.push(handle);
        decorations.push(...buildPreviewDecorations(state));
        return DecorationSet.create(state.doc, decorations);
      },

      handleDOMEvents: {
        mousedown(view, event) {
          return controllerFor(view)?.handleMouseDown(event) ?? false;
        },
      },
    },

    view(view: EditorView): PluginView {
      return new FillHandleController(view);
    },
  });
}

// Re-check an active session after an external transaction. Returns the
// session state (with the preview kept) when the drag is still valid,
// otherwise an empty state that removes the preview.
function revalidateSession(
  selection: EditorState['selection'],
  prev: TableFillHandleState,
): TableFillHandleState {
  const session = prev.session;
  if (!session) return prev;
  try {
    if (!(selection instanceof CellSelection)) return emptyState();
    const $anchorCell = selection.$anchorCell;
    const table = $anchorCell.node(-1);
    if (!table || table.type.spec.tableRole !== 'table') return emptyState();
    const tableStart = $anchorCell.start(-1);
    const map = TableMap.get(table);
    const currentSource = map.rectBetween(
      $anchorCell.pos - tableStart,
      selection.$headCell.pos - tableStart,
    );
    if (!rectsEqual(currentSource, session.source)) return emptyState();

    const signature = sourceSignature(table, map, session.source);
    if (signature !== session.signature) return emptyState();

    // A structurally broken grid (deleted cells/rows, collisions) invalidates
    // the drag even if the source block itself still fingerprints equal.
    if (map.problems?.some((problem) => problem.type !== 'colwidth mismatch')) {
      return emptyState();
    }

    if (prev.preview) {
      const preview = prev.preview;
      if (
        preview.left !== session.source.left ||
        preview.top !== session.source.top ||
        preview.right > map.width ||
        preview.bottom > map.height
      ) {
        return emptyState();
      }
      const endpointIndex =
        (preview.bottom - 1) * map.width + (preview.right - 1);
      const endpointPos = map.map[endpointIndex];
      const endpointCell = endpointPos ? table.nodeAt(endpointPos) : null;
      if (
        !endpointCell ||
        (endpointCell.type.spec.tableRole !== 'cell' &&
          endpointCell.type.spec.tableRole !== 'header_cell')
      ) {
        return emptyState();
      }
      const endpointRect = map.findCell(endpointPos);
      if (
        endpointRect.right < preview.right ||
        endpointRect.bottom < preview.bottom
      ) {
        return emptyState();
      }
    }
    return { session, preview: prev.preview };
  } catch {
    return emptyState();
  }
}
