import AbstractEvent from 'shared/AbstractEvent';

import {DragEvent, DragEventData} from '../../Draggable/DragEvent';

interface TreeMoveEventData extends DragEventData {
  dragEvent: DragEvent<DragEventData>;
  /**
   * The original tree node that is being dragged
   */
  node: HTMLElement;
  /**
   * The `ol[data-children]` list that is about to receive the node
   */
  parent: HTMLElement;
  /**
   * The sibling the node is inserted before, or `null` when appended
   */
  before: HTMLElement | null;
}

/**
 * Tree move event. Fired before every actual candidate change, i.e. before the
 * preview node is moved in the DOM. Cancel it to reject the candidate while
 * keeping the last legal preview.
 * @class TreeMoveEvent
 * @module TreeSortableEvent
 * @extends AbstractEvent
 */
export class TreeMoveEvent extends AbstractEvent<TreeMoveEventData> {
  static type = 'tree:move';
  static cancelable = true;

  /**
   * TreeMoveEvent constructor.
   * @constructs TreeMoveEvent
   * @param {TreeMoveEventData} data - Event data
   */
  constructor(public data: TreeMoveEventData) {
    super(data);
  }

  /**
   * The original tree node that is being dragged
   * @property node
   * @type {HTMLElement}
   * @readonly
   */
  get node() {
    return this.data.node;
  }

  /**
   * The list that is about to receive the node
   * @property parent
   * @type {HTMLElement}
   * @readonly
   */
  get parent() {
    return this.data.parent;
  }

  /**
   * The reference sibling, `null` means the node is appended
   * @property before
   * @type {HTMLElement|null}
   * @readonly
   */
  get before() {
    return this.data.before;
  }

  /**
   * Original drag event that triggered this tree move event
   * @property dragEvent
   * @type {DragEvent}
   * @readonly
   */
  get dragEvent() {
    return this.data.dragEvent;
  }
}
