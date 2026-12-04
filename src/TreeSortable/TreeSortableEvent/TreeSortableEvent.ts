import AbstractEvent from 'shared/AbstractEvent';

import {DragEvent, DragEventData} from '../../Draggable/DragEvent';

interface TreeSortableEventData {
  dragEvent: DragEvent<DragEventData>;
}

/**
 * Base tree sortable event
 * @class TreeSortableEvent
 * @module TreeSortableEvent
 * @extends AbstractEvent
 */
export class TreeSortableEvent<
  T extends TreeSortableEventData,
> extends AbstractEvent<TreeSortableEventData> {
  static type = 'tree';

  /**
   * TreeSortableEvent constructor.
   * @constructs TreeSortableEvent
   * @param {TreeSortableEventData} data - Event data
   */
  constructor(public data: T) {
    super(data);
  }

  /**
   * Original drag event that triggered this tree sortable event
   * @property dragEvent
   * @type {DragEvent}
   * @readonly
   */
  get dragEvent() {
    return this.data.dragEvent;
  }
}

interface TreeSortableMoveEventData extends TreeSortableEventData {
  node: HTMLElement;
  parent: HTMLElement;
  before: HTMLElement | null;
}

/**
 * Tree sortable move event. Fired whenever the drop candidate for the dragged
 * subtree actually changes, before the preview (and later the node itself) is
 * moved in the DOM. Canceling this event rejects the candidate position and
 * keeps the last accepted preview position.
 * @class TreeSortableMoveEvent
 * @module TreeSortableMoveEvent
 * @extends TreeSortableEvent
 */
export class TreeSortableMoveEvent extends TreeSortableEvent<TreeSortableMoveEventData> {
  static type = 'tree:move';
  static cancelable = true;

  /**
   * The original node being moved (carrying its whole subtree)
   * @property node
   * @type {HTMLElement}
   * @readonly
   */
  get node() {
    return this.data.node;
  }

  /**
   * The list element (`ol`) that will receive the node
   * @property parent
   * @type {HTMLElement}
   * @readonly
   */
  get parent() {
    return this.data.parent;
  }

  /**
   * The sibling node the dragged node will be inserted before,
   * or `null` when it will be appended as the last child
   * @property before
   * @type {HTMLElement|null}
   * @readonly
   */
  get before() {
    return this.data.before;
  }
}
