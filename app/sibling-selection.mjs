// Block-level sibling selection for nested ProseMirror documents.
//
// A SiblingSelection covers every direct sibling block between two block
// boundary positions in a single parent node (paragraphs and whole nested
// blockquotes alike).  Unlike a text selection it is mapped structurally:
// boundary inserts stay outside the range, inserts inside the range are
// absorbed, partial deletions shrink the range to the surviving complete
// blocks, and losing every selected block (or their parent container) falls
// back to an ordinary text cursor near the mapped head.
//
// The selection is registered with ProseMirror's Selection JSON registry
// under the id "siblingBlocks", so `Selection.fromJSON` round-trips it and the
// bundled history plugin restores its kind, range and direction through its
// custom bookmark.  No document snapshot is kept for undo -- history stores
// its inverse steps and position maps as usual.

import {Slice, Fragment} from 'prosemirror-model';
import {Selection, TextSelection} from 'prosemirror-state';
import {ReplaceStep} from 'prosemirror-transform';
import {closeHistory} from 'prosemirror-history';

export const SIBLING_SELECTION_TYPE = 'siblingBlocks';

function siblingError(message) {
  return new RangeError(`SiblingSelection: ${message}`);
}

function isBlockNode(node) {
  return !!node && !node.isInline && node.isBlock;
}

// Resolve a position that is expected to sit directly before a block node
// which is a direct child of the resolved parent.
function resolveBlockBoundary(doc, pos, label) {
  if (typeof pos !== 'number' || !Number.isFinite(pos) || !Number.isInteger(pos))
    throw siblingError(`${label} must be an integer position, got ${String(pos)}`);
  if (pos < 0 || pos > doc.content.size)
    throw siblingError(`${label} position ${pos} is out of range (0..${doc.content.size})`);
  let $pos;
  try {
    $pos = doc.resolve(pos);
  } catch (err) {
    throw siblingError(`${label} position ${pos} is not resolvable: ${err.message}`);
  }
  const node = $pos.nodeAfter;
  if (!isBlockNode(node))
    throw siblingError(`${label} position ${pos} does not point directly before a block node`);
  // At an exact child boundary the resolved index addresses nodeAfter inside
  // $pos.parent.  Positions inside a textblock yield an inline (or cut) node.
  if ($pos.textOffset !== 0 || $pos.parent.child($pos.index()) !== node)
    throw siblingError(`${label} position ${pos} is not a block boundary`);
  return {$pos, node, parent: $pos.parent, index: $pos.index()};
}

// Absolute before/after positions of every child of `parent`.  `parentBefore`
// is the position directly before `parent` itself, or null for the root doc.
function childBoundaries(parent, parentBefore) {
  const base = parentBefore == null ? 0 : parentBefore + 1;
  const result = [];
  let pos = base;
  for (let i = 0; i < parent.childCount; i++) {
    const node = parent.child(i);
    result.push({index: i, node, before: pos, after: pos + node.nodeSize});
    pos += node.nodeSize;
  }
  return result;
}

function nearNormalSelection(doc, pos) {
  const clamped = Math.max(0, Math.min(pos, doc.content.size));
  const $pos = doc.resolve(clamped);
  // Prefer a real text cursor; Selection.near always yields a legal selection.
  const text = Selection.findFrom($pos, 1, true) || Selection.findFrom($pos, -1, true);
  if (text) return text;
  return Selection.near($pos, 1);
}

// Map the lightweight descriptor of a sibling selection through a mapping.
// The descriptor only holds positions (never nodes or document snapshots).
function computeMapped(desc, mapping) {
  const probes = desc.blocks.map(pos => mapping.mapResult(pos, 1));
  const parentResult = desc.parentBefore == null
    ? null
    : mapping.mapResult(desc.parentBefore, 1);
  return {
    probes,
    parentResult,
    parentPos: desc.parentBefore == null ? null : mapping.map(desc.parentBefore, 1),
    lowerEdge: mapping.map(desc.lo, 1),   // before the first block: attach to the block after
    upperEdge: mapping.map(desc.hi, -1),  // after the last block: attach to the block before
    headPos: mapping.map(desc.headOuter, 1)
  };
}

function snapLowerIndex(children, p, contentBase, contentEnd) {
  for (const c of children) if (c.before === p) return c.index;
  for (const c of children) if (p > c.before && p < c.after) return c.index;
  for (const c of children) if (c.after === p) return c.index + 1;
  if (p <= contentBase) return 0;
  if (p >= contentEnd) return children.length;
  for (const c of children) if (c.after > p) return c.index;
  return children.length;
}

function snapUpperIndex(children, p, contentBase, contentEnd) {
  for (const c of children) if (c.after === p) return c.index;
  for (const c of children) if (c.before === p) return c.index - 1;
  for (const c of children) if (p > c.before && p < c.after) return c.index;
  if (p >= contentEnd) return children.length - 1;
  if (p <= contentBase) return -1;
  let last = -1;
  for (const c of children) if (c.before < p) last = c.index;
  return last;
}

// Reconstruct a SiblingSelection (or a fallback normal selection) in `doc`
// from a mapped descriptor bundle.  Shared by Selection.map and the bookmark.
function resolveMapped(doc, desc, mapped) {
  // The parent container was removed, or every one of the originally selected
  // blocks was deleted: do not re-attach to whatever now occupies the old
  // coordinates in a neighbouring container.
  if (mapped.parentResult && mapped.parentResult.deleted)
    return nearNormalSelection(doc, mapped.headPos);
  if (mapped.probes.length > 0 && mapped.probes.every(r => r.deleted))
    return nearNormalSelection(doc, mapped.headPos);

  let parent, parentBefore;
  if (desc.parentBefore == null) {
    parent = doc;
    parentBefore = null;
  } else {
    let $parent;
    try {
      $parent = doc.resolve(mapped.parentPos);
    } catch {
      return nearNormalSelection(doc, mapped.headPos);
    }
    const candidate = $parent.nodeAfter;
    if (!candidate || candidate.isInline)
      return nearNormalSelection(doc, mapped.headPos);
    parent = candidate;
    parentBefore = $parent.pos;
  }

  const children = childBoundaries(parent, parentBefore);
  const contentBase = parentBefore == null ? 0 : parentBefore + 1;
  const contentEnd = contentBase + parent.content.size;

  const iFirst = snapLowerIndex(children, mapped.lowerEdge, contentBase, contentEnd);
  const iLast = snapUpperIndex(children, mapped.upperEdge, contentBase, contentEnd);

  if (iFirst < 0 || iLast < 0 || iFirst > iLast || iLast >= children.length)
    return nearNormalSelection(doc, mapped.headPos);
  for (let i = iFirst; i <= iLast; i++)
    if (!isBlockNode(children[i].node))
      return nearNormalSelection(doc, mapped.headPos);

  return SiblingSelection.fromRange(doc, parent, parentBefore, iFirst, iLast, desc.reversed);
}

// Bookmark carrying the block-range descriptor so history can restore the
// custom selection instead of falling back to a text bookmark.
class SiblingBookmark {
  constructor(desc, mapped = null) {
    this.desc = desc;
    this.mapped = mapped;
  }

  map(mapping) {
    const mapped = computeMapped(this.desc, mapping);
    // Fold the mapped coordinates into the descriptor so repeated mappings
    // (history compression/rebasing) stay composable.
    const desc = {
      ...this.desc,
      parentBefore: mapped.parentPos,
      blocks: mapped.probes.map(r => r.pos),
      lo: mapped.lowerEdge,
      hi: mapped.upperEdge,
      headOuter: mapped.headPos
    };
    return new SiblingBookmark(desc, mapped);
  }

  resolve(doc) {
    if (this.mapped) return resolveMapped(doc, this.desc, this.mapped);
    try {
      return SiblingSelection.create(doc, this.desc.anchorBlock, this.desc.headBlock);
    } catch {
      return nearNormalSelection(doc, this.desc.headOuter);
    }
  }
}

export class SiblingSelection extends Selection {
  // `desc` is built by the static factories; `$anchor`/`$head` are the
  // resolved outer edges (range start/end in drag direction).
  constructor($anchor, $head, desc) {
    super($anchor, $head);
    this.desc = desc;
  }

  /// Create a sibling-block selection.  `anchorBlock` and `headBlock` are
  /// positions directly before the two drag-endpoint blocks.  The nodes must
  /// be direct children of the same parent; equal positions select one block.
  static create(doc, anchorBlock, headBlock) {
    const anchor = resolveBlockBoundary(doc, anchorBlock, 'anchorBlock');
    const head = resolveBlockBoundary(doc, headBlock, 'headBlock');
    if (anchor.parent !== head.parent)
      throw siblingError('anchorBlock and headBlock must be direct children of the same parent');

    const reversed = anchor.$pos.pos > head.$pos.pos;
    const iFirst = Math.min(anchor.index, head.index);
    const iLast = Math.max(anchor.index, head.index);
    const parent = anchor.parent;
    const parentBefore = parent === doc ? null : anchor.$pos.before(anchor.$pos.depth);
    return SiblingSelection.fromRange(doc, parent, parentBefore, iFirst, iLast, reversed,
      anchor.$pos.pos, head.$pos.pos);
  }

  // Build from a contiguous child index range.  When the endpoint block
  // positions are known (create), pass them; otherwise derive them from the
  // direction (used after mapping/snapping).
  static fromRange(doc, parent, parentBefore, iFirst, iLast, reversed,
                   anchorBlockPos = null, headBlockPos = null) {
    const children = childBoundaries(parent, parentBefore);
    if (iFirst < 0 || iLast >= children.length || iFirst > iLast)
      throw siblingError('block range indices out of bounds');
    for (let i = iFirst; i <= iLast; i++)
      if (!isBlockNode(children[i].node))
        throw siblingError(`child ${i} of ${parent.type.name} is not a block node`);

    const first = children[iFirst];
    const last = children[iLast];
    const lo = first.before;
    const hi = last.after;
    const anchorBlock = anchorBlockPos == null
      ? (reversed ? last.before : first.before)
      : anchorBlockPos;
    const headBlock = headBlockPos == null
      ? (reversed ? first.before : last.before)
      : headBlockPos;

    const anchorOuter = reversed ? hi : lo;
    const headOuter = reversed ? lo : hi;
    const desc = {
      reversed,
      parentBefore,
      anchorBlock,
      headBlock,
      blocks: children.slice(iFirst, iLast + 1).map(c => c.before),
      lo,
      hi,
      headOuter
    };
    return new SiblingSelection(doc.resolve(anchorOuter), doc.resolve(headOuter), desc);
  }

  // Closed slice spanning exactly the selected whole sibling blocks, with
  // their attributes, order and nested structure intact.
  content() {
    return this.$from.doc.slice(this.from, this.to);
  }

  eq(other) {
    return other instanceof SiblingSelection &&
      other.anchor === this.anchor &&
      other.head === this.head;
  }

  map(doc, mapping) {
    return resolveMapped(doc, this.desc, computeMapped(this.desc, mapping));
  }

  getBookmark() {
    return new SiblingBookmark(this.desc);
  }

  toJSON() {
    return {
      type: SIBLING_SELECTION_TYPE,
      anchorBlock: this.desc.anchorBlock,
      headBlock: this.desc.headBlock
    };
  }

  static fromJSON(doc, json) {
    if (!json || json.type !== SIBLING_SELECTION_TYPE)
      throw siblingError(`invalid JSON for ${SIBLING_SELECTION_TYPE}`);
    if (typeof json.anchorBlock !== 'number' || typeof json.headBlock !== 'number')
      throw siblingError('JSON must contain numeric anchorBlock and headBlock positions');
    return SiblingSelection.create(doc, json.anchorBlock, json.headBlock);
  }
}

Selection.jsonID(SIBLING_SELECTION_TYPE, SiblingSelection);

function cursorNearInsertionEnd(doc, endPos) {
  const $end = doc.resolve(endPos);
  // Backward text-only search puts the cursor at the end of the last inserted
  // block's text; forward search is the fallback when that block is atomic.
  const back = Selection.findFrom($end, -1, true);
  if (back instanceof TextSelection) return back;
  const forward = Selection.findFrom($end, 1, true);
  if (forward instanceof TextSelection) return forward;
  return Selection.near($end, -1);
}

// Replace the selected sibling-block range with a closed slice of blocks.
// Returns true when the command applies (or can apply in query mode), false
// for any other selection or invalid input.  With `dispatch` omitted the
// command only validates and never touches state or history.
export function replaceSiblingBlocks(state, slice, dispatch) {
  const selection = state && state.selection;
  if (!(selection instanceof SiblingSelection)) return false;

  if (!(slice instanceof Slice)) return false;
  // Only closed slices whose top level is a sequence of block nodes.
  if (slice.openStart !== 0 || slice.openEnd !== 0) return false;
  const replacement = slice.content;
  const isDeletion = replacement.childCount === 0;
  if (!isDeletion) {
    for (let i = 0; i < replacement.childCount; i++) {
      if (!isBlockNode(replacement.child(i))) return false;
    }
  }

  const doc = state.doc;
  const from = selection.from;
  const to = selection.to;
  let $from, $to;
  try {
    $from = doc.resolve(from);
    $to = doc.resolve(to);
  } catch {
    return false;
  }
  const parent = $from.parent;
  if ($to.parent !== parent) return false;

  // Boundary convention: $from.index() is the first selected child index and
  // $to.index() is the exclusive end index (the boundary after the last one).
  const iFirst = $from.index();
  const iEnd = $to.index();
  if (iFirst < 0 || iEnd <= iFirst || iEnd > parent.childCount) return false;

  let fragment = replacement;
  if (isDeletion) {
    if (!parent.canReplace(iFirst, iEnd, Fragment.empty)) {
      // Deleting every child (or otherwise leaving the parent unable to end):
      // refill the existing parent with the smallest legal content its rule
      // can generate.  The container itself (e.g. the nested blockquote) stays.
      let filled = null;
      try {
        filled = parent.type.createAndFill();
      } catch {
        filled = null;
      }
      if (!filled) return false;
      const fill = filled.content;
      if (fill.childCount === 0 || !parent.canReplace(iFirst, iEnd, fill)) return false;
      fragment = fill;
    }
  } else if (!parent.canReplace(iFirst, iEnd, fragment)) {
    return false;
  }

  const replacementSlice = new Slice(fragment, 0, 0);
  const tr = state.tr;
  const step = new ReplaceStep(from, to, replacementSlice);
  const result = tr.maybeStep(step);
  if (result.failed) return false;

  // Position just after the inserted content in the resulting document.
  let endPos = from + replacementSlice.size;
  const lastMap = tr.mapping.maps[tr.mapping.maps.length - 1];
  if (lastMap) lastMap.forEach((_oldStart, _oldEnd, _newStart, newEnd) => { endPos = newEnd; });
  tr.setSelection(cursorNearInsertionEnd(tr.doc, endPos));
  // A block replacement is its own undo group: fence it from adjacent normal
  // input even when positions are neighbouring and timestamps are close.
  closeHistory(tr);

  if (typeof dispatch === 'function') dispatch(tr);
  return true;
}
