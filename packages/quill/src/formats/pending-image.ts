import { EmbedBlot } from 'parchment';
import type { ScrollBlot } from 'parchment';
import pendingImageStore from '../core/pending-image-store.js';

export const PENDING_IMAGE_BLOT = 'pendingImage';
export const PENDING_IMAGE_CLASS = 'ql-pending-image';
export const PENDING_IMAGE_ERROR_CLASS = 'ql-pending-image--error';
export const PENDING_IMAGE_LABEL_CLASS = 'ql-pending-image__label';

/**
 * Inline, length-1 placeholder rendered while a local FileReader is in
 * flight (or after it failed/aborted). The Delta value is the stable slot
 * id; all state is looked up through {@link pendingImageStore}, so a blot
 * re-created by undo/redo or by restoring a deleted slot renders the
 * remembered status without restarting any read.
 */
class PendingImage extends EmbedBlot {
  static blotName = PENDING_IMAGE_BLOT;
  static tagName = 'SPAN';
  static className = PENDING_IMAGE_CLASS;

  domNode: HTMLSpanElement;
  private labelNode: HTMLSpanElement | null = null;

  static create(value: unknown): HTMLSpanElement {
    const id =
      typeof value === 'string'
        ? value
        : value != null && typeof value === 'object'
          ? String((value as { id?: unknown }).id ?? '')
          : '';
    const node = super.create() as HTMLSpanElement;
    node.setAttribute('contenteditable', 'false');
    node.classList.add(PENDING_IMAGE_CLASS);
    node.setAttribute('data-pending-id', id);

    const slot = pendingImageStore.get(id);
    const failed = slot?.status === 'rejected';
    node.setAttribute('data-pending-state', failed ? 'error' : 'pending');
    if (failed) {
      node.classList.add(PENDING_IMAGE_ERROR_CLASS);
      node.setAttribute('role', 'img');
      node.setAttribute('aria-label', slot?.error ? `图片读取失败：${slot.error}` : '图片读取失败');
    } else {
      node.setAttribute('aria-label', '图片读取中');
    }

    const label = document.createElement('span');
    label.className = PENDING_IMAGE_LABEL_CLASS;
    label.textContent = failed ? '图片读取失败' : '图片读取中…';
    node.appendChild(label);
    return node;
  }

  /**
   * The Delta value is the slot id only. Keeping the id as the sole value
   * makes identity survive Delta diffs, history inversion and redo.
   */
  static value(domNode: Element): string {
    return domNode.getAttribute('data-pending-id') || '';
  }

  constructor(scroll: ScrollBlot, node: Node) {
    super(scroll, node);
    this.labelNode = this.domNode.querySelector(
      `.${PENDING_IMAGE_LABEL_CLASS}`,
    ) as HTMLSpanElement | null;
    const id = this.domNode.getAttribute('data-pending-id') || '';
    const slot = pendingImageStore.get(id);
    if (slot?.status === 'rejected') {
      this.showError(slot.error);
    }
  }

  showError(message?: string): void {
    this.domNode.classList.add(PENDING_IMAGE_ERROR_CLASS);
    this.domNode.setAttribute('data-pending-state', 'error');
    const label = message ? `图片读取失败（${message}）` : '图片读取失败';
    this.domNode.setAttribute('aria-label', label);
    this.domNode.setAttribute('title', message || '图片读取失败');
    if (this.labelNode) {
      this.labelNode.textContent = label;
    }
  }

  showPending(): void {
    this.domNode.classList.remove(PENDING_IMAGE_ERROR_CLASS);
    this.domNode.setAttribute('data-pending-state', 'pending');
    this.domNode.setAttribute('aria-label', '图片读取中');
    this.domNode.removeAttribute('title');
    if (this.labelNode) {
      this.labelNode.textContent = '图片读取中…';
    }
  }
}

export default PendingImage;
