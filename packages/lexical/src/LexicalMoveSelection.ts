/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 */

import type {NodeKey} from './LexicalNode';
import type {PointType, RangeSelection} from './LexicalSelection';
import type {ElementNode} from './nodes/LexicalElementNode';
import type {LexicalNode} from './LexicalNode';

import {$getSelection, $isRangeSelection} from './LexicalSelection';
import {$getNodeByKey} from './LexicalUtils';

// Element nodes are recognized structurally to avoid an import cycle with
// nodes/LexicalElementNode (this module is loaded together with LexicalNode).
function $isElementNodeLike(
  node: LexicalNode | null,
): node is ElementNode {
  return (
    node !== null &&
    typeof (node as ElementNode).getChildrenKeys === 'function'
  );
}

/**
 * Description of a single already-attached node being relocated by one
 * mutation call (insertBefore / insertAfter / ElementNode.splice).
 *
 * Every coordinate is captured against the editor state tree that existed
 * when the mutation call started, before any child was unlinked or inserted.
 */
export type NodeMoveDescription = {
  nodeKey: NodeKey;
  oldParentKey: NodeKey;
  /** Index of the moved direct child within its parent, at call start. */
  oldIndex: number;
  newParentKey: NodeKey;
  /** Insertion slot (child index) in the target parent, at call start. */
  newIndex: number;
};

/**
 * A direct child removed from a parent during the call, expressed at call
 * start. Moved-away children and ordinary deletions are both removals; moved
 * children are added back through their insertion opening.
 */
type NodeRemoval = {
  parentKey: NodeKey;
  index: number;
};

/**
 * One target insertion opening: a slot in a parent that receives an ordered
 * block of nodes during a single call. A multi-node splice funnels the whole
 * inserted array through one opening, so an endpoint on that opening follows
 * the whole inserted block (right affinity).
 */
type NodeMoveOpening = {
  parentKey: NodeKey;
  /** Slot in the call-start tree. */
  slot: number;
  /** Number of nodes inserted through this opening. */
  count: number;
};

/**
 * Collects the move descriptions, removals, insertion openings and the set of
 * affected parents, so that selection endpoints can be remapped against the
 * same tree the move was expressed in.
 */
export class NodeMoveSelectionCapture {
  descriptions: Array<NodeMoveDescription> = [];
  /** Call-start child ordering of every parent touched by the call. */
  snapshots: Map<NodeKey, Array<NodeKey>> = new Map();
  private removals: Array<NodeRemoval> = [];
  private removalKeys: Set<string> | undefined = undefined;
  private openings: Array<NodeMoveOpening> = [];
  /**
   * The anchor/focus state as it was when the mutation call started. The
   * mutators may run legacy selection adjustments before the move contract is
   * applied, so remapping always reads these frozen offsets rather than the
   * live (possibly already shifted) points.
   */
  private endpoints: Array<{
    point: PointType;
    key: NodeKey;
    offset: number;
    type: 'text' | 'element';
  }> = [];

  /** Freezes the current selection endpoints against the call-start tree. */
  captureSelection(selection: RangeSelection): void {
    this.endpoints = [selection.anchor, selection.focus].map((point) => ({
      point,
      key: point.key,
      offset: point.offset,
      type: point.type,
    }));
  }

  snapshot(parent: ElementNode): void {
    const parentKey = parent.__key;
    if (!this.snapshots.has(parentKey)) {
      this.snapshots.set(parentKey, parent.getChildrenKeys());
    }
  }

  private addRemoval(parentKey: NodeKey, index: number): void {
    const key = `${parentKey}:${index}`;
    if (this.removalKeys === undefined) {
      this.removalKeys = new Set();
    }
    if (this.removalKeys.has(key)) {
      // A moved child that also sat in the delete range is a single removal.
      return;
    }
    this.removalKeys.add(key);
    this.removals.push({parentKey, index});
  }

  /**
   * Records a single-node insertion used by insertBefore / insertAfter.
   * Brand-new (unattached) nodes produce no move description and keep the
   * legacy insertion behavior; attached nodes are recorded as moves.
   */
  add(node: LexicalNode, newParent: ElementNode, newIndex: number): void {
    this.snapshot(newParent);
    this.openings.push({
      parentKey: newParent.__key,
      slot: newIndex,
      count: 1,
    });
    const oldParent = node.getParent();
    if (oldParent === null) {
      return;
    }
    this.snapshot(oldParent);
    const oldIndex = node.getIndexWithinParent();
    this.descriptions.push({
      nodeKey: node.__key,
      oldParentKey: oldParent.__key,
      oldIndex,
      newParentKey: newParent.__key,
      newIndex,
    });
    this.addRemoval(oldParent.__key, oldIndex);
  }

  /**
   * Records one ElementNode.splice call. The whole inserted array shares one
   * insertion opening; only already-attached members count as moves. Children
   * covered by deleteCount are recorded as ordinary deletions.
   */
  recordSplice(
    parent: ElementNode,
    start: number,
    deleteCount: number,
    nodesToInsert: Array<LexicalNode>,
  ): void {
    this.snapshot(parent);
    for (let i = 0; i < deleteCount; i++) {
      this.addRemoval(parent.__key, start + i);
    }
    if (nodesToInsert.length > 0) {
      this.openings.push({
        parentKey: parent.__key,
        slot: start,
        count: nodesToInsert.length,
      });
    }
    for (let i = 0; i < nodesToInsert.length; i++) {
      const node = nodesToInsert[i];
      const oldParent = node.getParent();
      if (oldParent !== null) {
        this.snapshot(oldParent);
        const oldIndex = node.getIndexWithinParent();
        this.descriptions.push({
          nodeKey: node.__key,
          oldParentKey: oldParent.__key,
          oldIndex,
          newParentKey: parent.__key,
          newIndex: start,
        });
        this.addRemoval(oldParent.__key, oldIndex);
      }
    }
  }
}

/**
 * Applies the unified node-move selection contract to the active
 * RangeSelection. Anchor and focus are handled independently, so forward,
 * backward and collapsed selections all follow the same rules.
 *
 * Text endpoints need no work here: they reference a node key that travels
 * with the moved node (including its descendants), and the UTF-16 offset is
 * preserved untouched.
 *
 * Element endpoints are remapped from the call-start tree:
 *  - an endpoint positioned directly after a moved direct child keeps
 *    following that child and is rewritten onto the new parent;
 *  - every other endpoint stays on its original parent. Its offset is first
 *    shifted left by every removal before it, then, with right affinity,
 *    shifted right by each insertion opening whose (removal-adjusted) slot is
 *    at or before it. Same-parent moves are counted once: the moved child is a
 *    removal at its old slot and a single insertion at the new slot.
 *
 * The resulting offset is bounded by the final child count, so a surviving
 * but emptied parent keeps an offset of zero and no endpoint can overshoot.
 */
export function $applyNodeMoveSelection(capture: NodeMoveSelectionCapture): void {
  const selection = $getSelection();
  const descriptions = capture.descriptions;
  if (!$isRangeSelection(selection) || descriptions.length === 0) {
    return;
  }
  for (const endpoint of capture.endpoints) {
    applyToPoint(capture, endpoint);
  }
}

function applyToPoint(
  capture: NodeMoveSelectionCapture,
  endpoint: {
    point: PointType;
    key: NodeKey;
    offset: number;
    type: 'text' | 'element';
  },
): void {
  const point = endpoint.point;
  if (endpoint.type !== 'element') {
    // Text endpoints follow the moved TextNode and keep their UTF-16 offset.
    return;
  }
  const pointKey = endpoint.key;
  const pointOffset = endpoint.offset;
  if (!capture.snapshots.has(pointKey)) {
    // The endpoint's parent is unaffected by this move; leave it alone.
    return;
  }
  const parent = $getNodeByKey(pointKey);
  if (!$isElementNodeLike(parent) || !parent.isAttached()) {
    // The parent itself disappeared; other mutation logic owns this endpoint.
    return;
  }
  const finalChildrenCount = parent.getChildrenKeys().length;

  // Follow rule: an element endpoint sitting directly behind a moved direct
  // child continues to sit directly behind that child, in its new parent.
  for (let i = 0; i < capture.descriptions.length; i++) {
    const description = capture.descriptions[i];
    if (
      description.oldParentKey === pointKey &&
      description.oldIndex + 1 === pointOffset
    ) {
      const newParent = $getNodeByKey(description.newParentKey);
      if ($isElementNodeLike(newParent)) {
        const movedIndex = newParent
          .getChildrenKeys()
          .indexOf(description.nodeKey);
        if (movedIndex !== -1) {
          point.set(description.newParentKey, movedIndex + 1, 'element');
          return;
        }
      }
    }
  }

  // Stay rule. First account for every child removed from this parent before
  // the call-start boundary.
  let newOffset = pointOffset;
  for (let i = 0; i < capture.removals.length; i++) {
    const removal = capture.removals[i];
    if (removal.parentKey !== pointKey) {
      continue;
    }
    if (removal.index < pointOffset) {
      newOffset--;
    }
  }

  // Then apply each insertion opening with right affinity. The opening slot is
  // expressed in the call-start tree, so translate it past the removals that
  // preceded it; an endpoint exactly on the slot lands after the block.
  for (let i = 0; i < capture.openings.length; i++) {
    const opening = capture.openings[i];
    if (opening.parentKey !== pointKey) {
      continue;
    }
    let removalsBeforeSlot = 0;
    for (let j = 0; j < capture.removals.length; j++) {
      const removal = capture.removals[j];
      if (
        removal.parentKey === pointKey &&
        removal.index < opening.slot
      ) {
        removalsBeforeSlot++;
      }
    }
    const adjustedSlot = opening.slot - removalsBeforeSlot;
    if (adjustedSlot <= newOffset) {
      newOffset += opening.count;
    }
  }

  newOffset = Math.max(0, Math.min(newOffset, finalChildrenCount));
  point.set(pointKey, newOffset, 'element');
}
