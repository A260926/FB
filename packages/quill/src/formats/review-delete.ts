import Inline from '../blots/inline.js';

/**
 * Inline marker blot for pending review-deletion ranges.
 *
 * The marker is a real inline format attached to the *original* document
 * content — the pending text/embed stays in the Quill Delta and stays
 * editable/selectable. There is deliberately no hidden copy of the content.
 *
 * Delta representation:
 * ```ts
 * { insert: 'Hello ', attributes: { bold: true } },
 * { insert: 'world', attributes: { 'review-delete': 'rd_1' } },
 * { insert: { image: 'x.png' }, attributes: { 'review-delete': 'rd_1' } },
 * { insert: '\n' },
 * ```
 *
 * DOM representation:
 * ```html
 * <span class="ql-review-delete" data-rd-id="rd_1">world</span>
 * ```
 *
 * The format value is the stable review item id. Two disjoint pending
 * ranges always carry distinct ids, so they can never merge into one
 * review item even if later edits move them next to each other.
 */
class ReviewDeleteMark extends Inline {
  static blotName = 'review-delete';
  static tagName = 'SPAN';
  static className = 'ql-review-delete';

  static create(value: string) {
    const node = super.create(value) as HTMLElement;
    node.setAttribute('data-rd-id', String(value));
    node.setAttribute('data-rd-pending', 'true');
    return node;
  }

  static formats(domNode: HTMLElement): string | undefined {
    return domNode.getAttribute('data-rd-id') || undefined;
  }
}

export default ReviewDeleteMark;
