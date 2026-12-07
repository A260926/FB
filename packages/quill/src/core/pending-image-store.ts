/**
 * Stable identity bookkeeping for pending image slots.
 *
 * A pending placeholder is identified by a globally unique slot id (never by
 * its numeric index inside the document). The same id travels with the Delta
 * op, the rendered blot DOM and the history stack, so asynchronous reads can
 * resolve the exact slot even after the document has been edited, undone or
 * redone.
 */

export type PendingSlotStatus = 'pending' | 'fulfilled' | 'rejected';

export interface PendingSlotState {
  /** Stable, call-independent identity of one placeholder slot. */
  id: string;
  /** Id of the upload batch (one `upload()` call) the slot belongs to. */
  batchId: string;
  /** Position of the file inside its batch, preserving selection order. */
  order: number;
  status: PendingSlotStatus;
  /** Real data URL once the FileReader succeeds. */
  dataUrl?: string;
  /** Human/debug reason when the read fails or is aborted. */
  error?: string;
}

class PendingImageStore {
  private slots = new Map<string, PendingSlotState>();

  register(state: PendingSlotState): PendingSlotState {
    this.slots.set(state.id, state);
    return state;
  }

  get(id: string): PendingSlotState | undefined {
    return this.slots.get(id);
  }

  resolve(id: string, dataUrl: string): void {
    const slot = this.slots.get(id);
    if (slot == null || slot.status !== 'pending') return;
    slot.status = 'fulfilled';
    slot.dataUrl = dataUrl;
  }

  reject(id: string, error?: string): void {
    const slot = this.slots.get(id);
    if (slot == null || slot.status !== 'pending') return;
    slot.status = 'rejected';
    slot.error = error;
  }
}

/**
 * Module-level singleton shared by the uploader controller and the
 * placeholder blot. Ids are unique across editor instances in a process.
 */
const pendingImageStore = new PendingImageStore();

export default pendingImageStore;
