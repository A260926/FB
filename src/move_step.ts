import {Fragment, Node, ResolvedPos, Schema} from "prosemirror-model"

import {Step, StepResult} from "./step"
import {StepMap, Mappable, MapResult} from "./map"

// A map that describes a move as a permutation rather than as a
// deletion followed by an insertion. Interior positions of the moved
// content map along with that content, and no position is reported as
// deleted, since moving doesn't remove any content from the document.
class MoveStepMap extends StepMap {
  constructor(
    readonly from: number,
    readonly to: number,
    readonly target: number
  ) {
    super(moveRanges(from, to, target))
  }

  // @internal
  _map(pos: number, assoc: number, simple: boolean) {
    let result = mapMovedPosition(this.from, this.to, this.target, pos, assoc)
    return simple ? result : new MapResult(result, 0, null)
  }

  invert() {
    let {from, to, target} = invertedMove(this.from, this.to, this.target)
    return new MoveStepMap(from, to, target)
  }

  // Keep a useful debugging representation, and make it clear that
  // this map isn't a plain replace map.
  toString() {
    return `move(${this.from},${this.to},${this.target})`
  }
}

function moveRanges(from: number, to: number, target: number): number[] {
  let size = to - from
  return target > to
    ? [from, size, 0, target, 0, size]
    : [target, 0, size, from, size, 0]
}

function mapMovedPosition(from: number, to: number, target: number, pos: number, assoc: number) {
  let size = to - from
  if (target > to) {
    // The source moves to the right. Content between the source and
    // the target shifts left by the size of the source.
    let shift = target - to
    if (pos <= from)
      return pos == from ? (assoc < 0 ? from : from + shift) : pos
    if (pos < to) return pos + shift
    if (pos == to) return assoc < 0 ? to + shift : from
    if (pos < target) return pos - size
    if (pos == target) return assoc < 0 ? target - size : target
    return pos
  } else if (target < from) {
    // The source moves to the left. Content between the target and
    // the source shifts right by the size of the source.
    let shift = from - target
    if (pos <= target)
      return pos == target ? (assoc < 0 ? target : target + size) : pos
    if (pos < from) return pos + size
    if (pos == from) return assoc < 0 ? from + size : target
    if (pos < to) return pos - shift
    if (pos == to) return assoc < 0 ? target + size : to
    return pos
  } else {
    // Moving a range onto one of its own edges is a no-op.
    return pos
  }
}

function invertedMove(from: number, to: number, target: number) {
  let size = to - from
  if (target == from || target == to) return {from, to, target: from}
  return target > to
    ? {from: target - size, to: target, target: from}
    : {from: target, to: target + size, target: to}
}

/// A step that moves a range of sibling nodes to a different position
/// within the same parent node. Unlike a delete followed by an insert,
/// this keeps the moved content (and positions inside it) alive, which
/// is important for things like comments anchored to that content.
export class MoveStep extends Step {
  /// Create a move step. `from` and `to` delimit the range to move
  /// (positions in the document before the move), and `target` is a
  /// child boundary in the same parent node to which the range should
  /// be moved.
  constructor(
    /// The start of the moved range.
    readonly from: number,
    /// The end of the moved range.
    readonly to: number,
    /// The position to move the range to.
    readonly target: number
  ) {
    super()
  }

  apply(doc: Node) {
    let info = analyzeMove(doc, this.from, this.to, this.target)
    if (typeof info == "string") return StepResult.fail(info)
    // Moving a range to either of its own edges is a no-op.
    if (info.targetIndex == info.fromIndex || info.targetIndex == info.toIndex)
      return StepResult.ok(doc)

    let parent = info.parent, depth = info.depth
    let {fromIndex, toIndex, targetIndex} = info
    let children: Node[] = []
    for (let i = 0; i < parent.childCount; i++) children.push(parent.child(i))
    let moved = children.slice(fromIndex, toIndex)
    let rest = children.slice(0, fromIndex).concat(children.slice(toIndex))
    let insertAt = targetIndex >= toIndex
      ? targetIndex - (toIndex - fromIndex)
      : targetIndex
    let content = Fragment.fromArray(rest.slice(0, insertAt).concat(moved, rest.slice(insertAt)))

    if (!parent.type.validContent(content))
      return StepResult.fail("Move would violate the parent content constraints")

    let updated = parent.copy(content)
    for (let d = depth - 1; d >= 0; d--) {
      let ancestor = info.$from.node(d)
      updated = ancestor.copy(ancestor.content.replaceChild(info.$from.index(d), updated))
    }
    return StepResult.ok(updated)
  }

  getMap(): StepMap {
    if (this.target == this.from || this.target == this.to) return StepMap.empty
    return new MoveStepMap(this.from, this.to, this.target)
  }

  invert(_doc: Node): Step {
    let {from, to, target} = invertedMove(this.from, this.to, this.target)
    return new MoveStep(from, to, target)
  }

  map(mapping: Mappable): Step | null {
    let from = mapping.mapResult(this.from, 1)
    let to = mapping.mapResult(this.to, -1)
    let target = mapping.mapResult(this.target, 1)
    let targetBefore = mapping.mapResult(this.target, -1)

    // A source whose first or last content was deleted, or a target
    // boundary with deleted content on either side, can't be used as
    // the basis for a move.
    if (from.deleted || to.deleted) return null
    if (target.deleted || targetBefore.deleted) return null
    // Likewise, a source from which whole nodes were removed can't be
    // moved. Insertions within it are fine—they simply become part of
    // the moved range.
    for (let pos = this.from + 1; pos < this.to; pos++)
      if (mapping.mapResult(pos, -1).deleted || mapping.mapResult(pos, 1).deleted) return null
    let oldSize = this.to - this.from, newSize = to.pos - from.pos
    if (newSize <= 0 || newSize < oldSize) return null
    if (target.pos > from.pos && target.pos < to.pos) return null
    return new MoveStep(from.pos, to.pos, target.pos)
  }

  toJSON(): any {
    return {stepType: "move", from: this.from, to: this.to, target: this.target}
  }

  static fromJSON(_schema: Schema, json: any): MoveStep {
    if (typeof json.from != "number" || typeof json.to != "number" || typeof json.target != "number")
      throw new RangeError("Invalid input for MoveStep.fromJSON")
    return new MoveStep(json.from, json.to, json.target)
  }
}

Step.jsonID("move", MoveStep)

interface MoveInfo {
  $from: ResolvedPos
  depth: number
  parent: Node
  parentStart: number
  fromIndex: number
  toIndex: number
  targetIndex: number
}

// Analyze a move against a document, returning either the details
// needed to perform it or a failure message. All three positions are
// interpreted in the document before the move.
function analyzeMove(doc: Node, from: number, to: number, target: number): MoveInfo | string {
  if (!Number.isInteger(from) || !Number.isInteger(to) || !Number.isInteger(target))
    return "Move positions must be integers"
  if (!(from >= 0 && from <= doc.content.size && to >= 0 && to <= doc.content.size &&
        target >= 0 && target <= doc.content.size))
    return "Move positions are outside of the document"
  if (to <= from) return "Move source range must be non-empty"

  let $from = doc.resolve(from)
  let depth = $from.sharedDepth(to)
  let parent = $from.node(depth)

  let parentStart = $from.start(depth), parentEnd = parentStart + parent.content.size
  if (from < parentStart || to > parentEnd || target < parentStart || target > parentEnd)
    return "Move target must be inside the same parent as the source"

  let fromIndex = childBoundary(parent, parentStart, from)
  if (fromIndex == null) return "Move source must start at a child boundary"
  let toIndex = childBoundary(parent, parentStart, to)
  if (toIndex == null) return "Move source must end at a child boundary"
  let targetIndex = childBoundary(parent, parentStart, target)
  if (targetIndex == null) return "Move target must be at a child boundary"

  if (toIndex <= fromIndex) return "Move source range must be non-empty"
  if (targetIndex > fromIndex && targetIndex < toIndex)
    return "Move target must not be inside the source range"

  return {$from, depth, parent, parentStart, fromIndex, toIndex, targetIndex}
}

function childBoundary(parent: Node, parentStart: number, pos: number): number | null {
  let relative = pos - parentStart
  if (relative < 0 || relative > parent.content.size) return null
  let found = parent.content.findIndex(relative)
  return found.offset == relative ? found.index : null
}
