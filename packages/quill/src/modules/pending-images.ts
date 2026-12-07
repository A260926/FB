import Delta from 'quill-delta';
import type Quill from '../core/quill.js';
import Emitter from '../core/emitter.js';
import { Range } from '../core/selection.js';
import pendingImageStore from '../core/pending-image-store.js';
import type { PendingSlotState } from '../core/pending-image-store.js';

let idCounter = 0;

function uniqueId(prefix: string): string {
  idCounter += 1;
  return `${prefix}-${Date.now().toString(36)}-${idCounter.toString(36)}-${Math.random()
    .toString(36)
    .slice(2, 8)}`;
}

export interface PendingImageBatch {
  id: string;
  /** Slot ids in file/selection order. */
  slotIds: string[];
  /** Validated range of the originating `upload()` call. */
  index: number;
  length: number;
}

interface DeltaInsertObject {
  [key: string]: unknown;
}

/**
 * Drives the pending-image mode of the uploader.
 *
 * Contract highlights:
 * - One `start()` call replaces the whole validated range with one length-1
 *   placeholder per accepted file, in order, as a single USER change (one
 *   history step).
 * - Every slot has a stable id; completions locate the *live* slot by id in
 *   the current Delta instead of by the call-local numeric index.
 * - Read outcomes are remembered in {@link pendingImageStore} even when the
 *   slot is currently absent from the document (undone or deleted); late
 *   callbacks never mutate the document in that case.
 * - Completion transitions are applied outside history recording so they only
 *   complete the batch's existing undo step.
 * - When a slot is re-materialized by undo/redo (or by undoing a deletion),
 *   a remembered fulfilled result is upgraded to a real image; rejected slots
 *   render as the error placeholder from the store; pending slots stay as
 *   waiting slots and no read is restarted.
 */
class PendingImageController {
  readonly batches = new Map<string, PendingImageBatch>();

  private reconciling = false;

  constructor(private readonly quill: Quill) {
    // Re-materialized slots (history undo/redo, or undo of a slot deletion)
    // may already carry a remembered outcome. Upgrade fulfilled ones.
    this.quill.on(Emitter.events.TEXT_CHANGE, () => {
      this.reconcileSettledSlots();
    });
  }

  /**
   * Validate the range, insert the placeholder group and start local reads.
   * Range validation runs before any FileReader is created and before the
   * document is touched.
   */
  start(range: Range, files: File[]): PendingImageBatch {
    validatePendingRange(this.quill, range);

    const batchId = uniqueId('batch');
    const slotIds = files.map((_file, order) => {
      const id = uniqueId('slot');
      const state: PendingSlotState = {
        id,
        batchId,
        order,
        status: 'pending',
      };
      pendingImageStore.register(state);
      return id;
    });
    const batch: PendingImageBatch = {
      id: batchId,
      slotIds,
      index: range.index,
      length: range.length,
    };
    this.batches.set(batchId, batch);

    // One Delta: retain to the range start, remove the selected range, then
    // append one length-1 placeholder op per file in order.
    const change = new Delta()
      .retain(range.index)
      .delete(range.length);
    slotIds.forEach((id) => {
      change.insert({ pendingImage: id });
    });
    this.quill.updateContents(change, Emitter.sources.USER);

    // Caret immediately after the whole group. Completion callbacks never
    // touch the selection.
    this.quill.setSelection(
      new Range(range.index + slotIds.length, 0),
      Emitter.sources.SILENT,
    );

    // Reads start only after the placeholders exist in the model.
    files.forEach((file, order) => {
      this.startRead(slotIds[order], file);
    });

    return batch;
  }

  getSlot(id: string): PendingSlotState | undefined {
    return pendingImageStore.get(id);
  }

  getBatch(batchId: string): PendingImageBatch | undefined {
    return this.batches.get(batchId);
  }

  private startRead(slotId: string, file: File): void {
    const reader = new FileReader();
    reader.onload = () => {
      const dataUrl = typeof reader.result === 'string' ? reader.result : '';
      pendingImageStore.resolve(slotId, dataUrl);
      this.transitionSlot(slotId);
    };
    reader.onerror = () => {
      pendingImageStore.reject(slotId, reader.error?.message ?? 'read error');
      this.transitionSlot(slotId);
    };
    reader.onabort = () => {
      pendingImageStore.reject(slotId, 'read aborted');
      this.transitionSlot(slotId);
    };
    reader.readAsDataURL(file);
  }

  /**
   * Apply a slot's remembered outcome to the live document if its placeholder
   * is currently present. When the slot is absent (batch undone, slot deleted)
   * the outcome stays in the store only.
   */
  private transitionSlot(id: string): void {
    const slot = pendingImageStore.get(id);
    if (slot == null || slot.status === 'pending') return;
    const position = this.findSlotPosition(id);
    if (position == null) return;

    if (slot.status === 'fulfilled' && slot.dataUrl) {
      const change = new Delta()
        .retain(position)
        .delete(1)
        .insert({ image: slot.dataUrl });
      this.applyWithoutHistory(change);
      return;
    }

    // Failed/aborted: replace the same identity with a fresh placeholder op;
    // the blot renders the distinguishable error state from the store.
    const change = new Delta()
      .retain(position)
      .delete(1)
      .insert({ pendingImage: id });
    this.applyWithoutHistory(change);
  }

  /**
   * After any document change, find placeholder ops whose slot already has a
   * fulfilled result but which were re-materialized as pending slots (history
   * redo or undo of a deletion) and upgrade them to real image embeds.
   */
  private reconcileSettledSlots(): void {
    if (this.reconciling) return;
    const fulfilledIds: string[] = [];
    this.forEachPendingSlot((id) => {
      const slot = pendingImageStore.get(id);
      if (slot?.status === 'fulfilled') {
        fulfilledIds.push(id);
      }
    });
    if (fulfilledIds.length === 0) return;

    this.reconciling = true;
    try {
      fulfilledIds.forEach((id) => this.transitionSlot(id));
    } finally {
      this.reconciling = false;
    }
  }

  /**
   * Run a completion/reconciliation edit without creating or merging a
   * history undo step: it only fills in the batch step already recorded.
   */
  private applyWithoutHistory(change: Delta): void {
    const history = this.quill.history;
    const previousIgnore = history.ignoreChange;
    history.ignoreChange = true;
    try {
      this.quill.updateContents(change, Emitter.sources.USER);
    } finally {
      history.ignoreChange = previousIgnore;
    }
  }

  /** Return the Delta index of the live placeholder op with the given id. */
  private findSlotPosition(id: string): number | null {
    let found: number | null = null;
    this.forEachPendingSlot((slotId, index) => {
      if (slotId === id && found == null) {
        found = index;
      }
    });
    return found;
  }

  /**
   * Iterate every live `{ pendingImage: id }` op with its Delta index. Each
   * embed op has length 1.
   */
  private forEachPendingSlot(
    visit: (id: string, index: number) => void,
  ): void {
    let index = 0;
    this.quill.getContents().ops.forEach((op) => {
      const insert = op.insert as string | DeltaInsertObject | undefined;
      if (insert != null && typeof insert === 'object') {
        const value = (insert as DeltaInsertObject).pendingImage;
        if (typeof value === 'string') {
          visit(value, index);
        }
      }
      index += typeof op.insert === 'string' ? op.insert.length : 1;
    });
  }
}

/**
 * Strict range validation for pending uploads. The range must be a real,
 * integer, in-document range and must not swallow the terminal newline that
 * every Quill text document ends with. Throws before any read or edit.
 */
export function validatePendingRange(quill: Quill, range: Range | null | undefined): void {
  if (
    range == null ||
    typeof range.index !== 'number' ||
    typeof range.length !== 'number' ||
    !Number.isFinite(range.index) ||
    !Number.isFinite(range.length)
  ) {
    throw new RangeError('[pendingImages] upload requires a valid Range');
  }
  const { index, length } = range;
  if (!Number.isInteger(index) || !Number.isInteger(length) || index < 0 || length < 0) {
    throw new RangeError(
      '[pendingImages] range index and length must be non-negative integers',
    );
  }
  const docLength = quill.getLength();
  const end = index + length;
  if (index > docLength || end > docLength) {
    throw new RangeError(
      `[pendingImages] range ${index}+${length} is outside the document (length ${docLength})`,
    );
  }
  const lastUnit = quill.getText(Math.max(0, docLength - 1), 1);
  const hasTerminalNewline = lastUnit === '\n';
  if (hasTerminalNewline && length > 0 && end >= docLength) {
    throw new RangeError(
      '[pendingImages] refusing to replace the terminal newline of the document',
    );
  }
  if (hasTerminalNewline && length === 0 && index >= docLength) {
    throw new RangeError(
      '[pendingImages] collapsed range must be inside the document, not after the terminal newline',
    );
  }
}

export default PendingImageController;
