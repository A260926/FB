import {findWrapping, liftTarget, canSplit, ReplaceAroundStep, canJoin} from "prosemirror-transform"
import {Slice, Fragment, Node, Schema, NodeSpec, DOMOutputSpec, NodeType, Attrs, NodeRange} from "prosemirror-model"
import OrderedMap from "orderedmap"
import {Command, EditorState, Transaction, NodeSelection, TextSelection, Selection} from "prosemirror-state"

const olDOM: DOMOutputSpec = ["ol", 0], ulDOM: DOMOutputSpec = ["ul", 0], liDOM: DOMOutputSpec = ["li", 0]

/// An ordered list [node spec](#model.NodeSpec). Has a single
/// attribute, `order`, which determines the number at which the list
/// starts counting, and defaults to 1. Represented as an `<ol>`
/// element.
export const orderedList = {
  attrs: {order: {default: 1, validate: "number"}},
  parseDOM: [{tag: "ol", getAttrs(dom: HTMLElement) {
    return {order: dom.hasAttribute("start") ? +dom.getAttribute("start")! : 1}
  }}],
  toDOM(node) {
    return node.attrs.order == 1 ? olDOM : ["ol", {start: node.attrs.order}, 0]
  }
} as NodeSpec

/// A bullet list node spec, represented in the DOM as `<ul>`.
export const bulletList: NodeSpec = {
  parseDOM: [{tag: "ul"}],
  toDOM() { return ulDOM }
}

/// A list item (`<li>`) spec.
export const listItem: NodeSpec = {
  parseDOM: [{tag: "li"}],
  toDOM() { return liDOM },
  defining: true
}

function add(obj: {[prop: string]: any}, props: {[prop: string]: any}) {
  let copy: {[prop: string]: any} = {}
  for (let prop in obj) copy[prop] = obj[prop]
  for (let prop in props) copy[prop] = props[prop]
  return copy
}

/// Convenience function for adding list-related node types to a map
/// specifying the nodes for a schema. Adds
/// [`orderedList`](#schema-list.orderedList) as `"ordered_list"`,
/// [`bulletList`](#schema-list.bulletList) as `"bullet_list"`, and
/// [`listItem`](#schema-list.listItem) as `"list_item"`.
///
/// `itemContent` determines the content expression for the list items.
/// If you want the commands defined in this module to apply to your
/// list structure, it should have a shape like `"paragraph block*"` or
/// `"paragraph (ordered_list | bullet_list)*"`. `listGroup` can be
/// given to assign a group name to the list node types, for example
/// `"block"`.
export function addListNodes(nodes: OrderedMap<NodeSpec>, itemContent: string, listGroup?: string): OrderedMap<NodeSpec> {
  return nodes.append({
    ordered_list: add(orderedList, {content: "list_item+", group: listGroup}),
    bullet_list: add(bulletList, {content: "list_item+", group: listGroup}),
    list_item: add(listItem, {content: itemContent})
  })
}

/// Returns a command function that wraps the selection in a list with
/// the given type an attributes. If `dispatch` is null, only return a
/// value to indicate whether this is possible, but don't actually
/// perform the change.
export function wrapInList(listType: NodeType, attrs: Attrs | null = null): Command {
  return function(state: EditorState, dispatch?: (tr: Transaction) => void) {
    let {$from, $to} = state.selection
    let range = $from.blockRange($to)
    if (!range) return false
    let tr = dispatch ? state.tr : null
    if (!wrapRangeInList(tr, range, listType, attrs)) return false
    if (dispatch) dispatch(tr!.scrollIntoView())
    return true
  }
}

/// Try to wrap the given node range in a list of the given type.
/// Return `true` when this is possible, `false` otherwise. When `tr`
/// is non-null, the wrapping is added to that transaction. When it is
/// `null`, the function only queries whether the wrapping is
/// possible.
export function wrapRangeInList(tr: Transaction | null, range: NodeRange, listType: NodeType, attrs: Attrs | null = null) {
  let doJoin = false, outerRange = range, doc = range.$from.doc
  // This is at the top of an existing list item
  if (range.depth >= 2 && range.$from.node(range.depth - 1).type.compatibleContent(listType) && range.startIndex == 0) {
    // Don't do anything if this is the top of the list
    if (range.$from.index(range.depth - 1) == 0) return false
    let $insert = doc.resolve(range.start - 2)
    outerRange = new NodeRange($insert, $insert, range.depth)
    if (range.endIndex < range.parent.childCount)
      range = new NodeRange(range.$from, doc.resolve(range.$to.end(range.depth)), range.depth)
    doJoin = true
  }
  let wrap = findWrapping(outerRange, listType, attrs, range)
  if (!wrap) return false
  if (tr) doWrapInList(tr, range, wrap, doJoin, listType)
  return true
}

function doWrapInList(tr: Transaction, range: NodeRange, wrappers: {type: NodeType, attrs?: Attrs | null}[],
                      joinBefore: boolean, listType: NodeType) {
  let content = Fragment.empty
  for (let i = wrappers.length - 1; i >= 0; i--)
    content = Fragment.from(wrappers[i].type.create(wrappers[i].attrs, content))

  tr.step(new ReplaceAroundStep(range.start - (joinBefore ? 2 : 0), range.end, range.start, range.end,
                                new Slice(content, 0, 0), wrappers.length, true))

  let found = 0
  for (let i = 0; i < wrappers.length; i++) if (wrappers[i].type == listType) found = i + 1
  let splitDepth = wrappers.length - found

  let splitPos = range.start + wrappers.length - (joinBefore ? 2 : 0), parent = range.parent
  for (let i = range.startIndex, e = range.endIndex, first = true; i < e; i++, first = false) {
    if (!first && canSplit(tr.doc, splitPos, splitDepth)) {
      tr.split(splitPos, splitDepth)
      splitPos += 2 * splitDepth
    }
    splitPos += parent.child(i).nodeSize
  }
  return tr
}

/// Build a command that splits a non-empty textblock at the top level
/// of a list item by also splitting that list item.
export function splitListItem(itemType: NodeType, itemAttrs?: Attrs): Command {
  return function(state: EditorState, dispatch?: (tr: Transaction) => void) {
    let {$from, $to, node} = state.selection as NodeSelection
    if ((node && node.isBlock) || $from.depth < 2 || !$from.sameParent($to)) return false
    let grandParent = $from.node(-1)
    if (grandParent.type != itemType) return false
    if ($from.parent.content.size == 0 && $from.node(-1).childCount == $from.indexAfter(-1)) {
      // In an empty block. If this is a nested list, the wrapping
      // list item should be split. Otherwise, bail out and let next
      // command handle lifting.
      if ($from.depth == 3 || $from.node(-3).type != itemType ||
          $from.index(-2) != $from.node(-2).childCount - 1) return false
      if (dispatch) {
        let wrap = Fragment.empty
        let depthBefore = $from.index(-1) ? 1 : $from.index(-2) ? 2 : 3
        // Build a fragment containing empty versions of the structure
        // from the outer list item to the parent node of the cursor
        for (let d = $from.depth - depthBefore; d >= $from.depth - 3; d--)
          wrap = Fragment.from($from.node(d).copy(wrap))
        let depthAfter = $from.indexAfter(-1) < $from.node(-2).childCount ? 1
            : $from.indexAfter(-2) < $from.node(-3).childCount ? 2 : 3
        // Add a second list item with an empty default start node
        wrap = wrap.append(Fragment.from(itemType.createAndFill()))
        let start = $from.before($from.depth - (depthBefore - 1))
        let tr = state.tr.replace(start, $from.after(-depthAfter), new Slice(wrap, 4 - depthBefore, 0))
        let sel = -1
        tr.doc.nodesBetween(start, tr.doc.content.size, (node, pos) => {
          if (sel > -1) return false
          if (node.isTextblock && node.content.size == 0) sel = pos + 1
        })
        if (sel > -1) tr.setSelection(Selection.near(tr.doc.resolve(sel)))
        dispatch(tr.scrollIntoView())
      }
      return true
    }
    let nextType = $to.pos == $from.end() ? grandParent.contentMatchAt(0).defaultType : null
    let tr = state.tr.delete($from.pos, $to.pos)
    let types = nextType ? [itemAttrs ? {type: itemType, attrs: itemAttrs} : null, {type: nextType}] : undefined
    if (!canSplit(tr.doc, $from.pos, 2, types)) return false
    if (dispatch) dispatch(tr.split($from.pos, 2, types).scrollIntoView())
    return true
  }
}

/// Acts like [`splitListItem`](#schema-list.splitListItem), but
/// without resetting the set of active marks at the cursor.
export function splitListItemKeepMarks(itemType: NodeType, itemAttrs?: Attrs): Command {
  let split = splitListItem(itemType, itemAttrs)
  return (state, dispatch) => {
    return split(state, dispatch && (tr => {
      let marks = state.storedMarks || (state.selection.$to.parentOffset && state.selection.$from.marks())
      if (marks) tr.ensureMarks(marks)
      dispatch(tr)
    }))
  }
}

/// Create a command to lift the list item around the selection up into
/// a wrapping list.
export function liftListItem(itemType: NodeType): Command {
  return function(state: EditorState, dispatch?: (tr: Transaction) => void) {
    let {$from, $to} = state.selection
    let range = $from.blockRange($to, node => node.childCount > 0 && node.firstChild!.type == itemType)
    if (!range) return false
    if (!dispatch) return true
    if ($from.node(range.depth - 1).type == itemType) // Inside a parent list
      return liftToOuterList(state, dispatch, itemType, range)
    else // Outer list node
      return liftOutOfList(state, dispatch, range)
  }
}

function liftToOuterList(state: EditorState, dispatch: (tr: Transaction) => void, itemType: NodeType, range: NodeRange) {
  let tr = state.tr, end = range.end, endOfList = range.$to.end(range.depth)
  if (end < endOfList) {
    // There are siblings after the lifted items, which must become
    // children of the last item
    tr.step(new ReplaceAroundStep(end - 1, endOfList, end, endOfList,
                                  new Slice(Fragment.from(itemType.create(null, range.parent.copy())), 1, 0), 1, true))
    range = new NodeRange(tr.doc.resolve(range.$from.pos), tr.doc.resolve(endOfList), range.depth)
  }
  const target = liftTarget(range)
  if (target == null) return false
  tr.lift(range, target)
  let $after = tr.doc.resolve(tr.mapping.map(end, -1) - 1)
  if (canJoin(tr.doc, $after.pos) && $after.nodeBefore!.type == $after.nodeAfter!.type) tr.join($after.pos)
  dispatch(tr.scrollIntoView())
  return true
}

function liftOutOfList(state: EditorState, dispatch: (tr: Transaction) => void, range: NodeRange) {
  let tr = state.tr, list = range.parent
  // Merge the list items into a single big item
  for (let pos = range.end, i = range.endIndex - 1, e = range.startIndex; i > e; i--) {
    pos -= list.child(i).nodeSize
    tr.delete(pos - 1, pos + 1)
  }
  let $start = tr.doc.resolve(range.start), item = $start.nodeAfter!
  if (tr.mapping.map(range.end) != range.start + $start.nodeAfter!.nodeSize) return false
  let atStart = range.startIndex == 0, atEnd = range.endIndex == list.childCount
  let parent = $start.node(-1), indexBefore = $start.index(-1)
  if (!parent.canReplace(indexBefore + (atStart ? 0 : 1), indexBefore + 1,
                         item.content.append(atEnd ? Fragment.empty : Fragment.from(list))))
    return false
  let start = $start.pos, end = start + item.nodeSize
  // Strip off the surrounding list. At the sides where we're not at
  // the end of the list, the existing list is closed. At sides where
  // this is the end, it is overwritten to its end.
  tr.step(new ReplaceAroundStep(start - (atStart ? 1 : 0), end + (atEnd ? 1 : 0), start + 1, end - 1,
                                new Slice((atStart ? Fragment.empty : Fragment.from(list.copy(Fragment.empty)))
                                          .append(atEnd ? Fragment.empty : Fragment.from(list.copy(Fragment.empty))),
                                          atStart ? 0 : 1, atEnd ? 0 : 1), atStart ? 0 : 1))
  dispatch(tr.scrollIntoView())
  return true
}

/// Create a command to sink the list item around the selection down
/// into an inner list.
export function sinkListItem(itemType: NodeType): Command {
  return function(state, dispatch) {
    let {$from, $to} = state.selection
    let range = $from.blockRange($to, node => node.childCount > 0 && node.firstChild!.type == itemType)
    if (!range) return false
    let startIndex = range.startIndex
    if (startIndex == 0) return false
    let parent = range.parent, nodeBefore = parent.child(startIndex - 1)
    if (nodeBefore.type != itemType) return false

    if (dispatch) {
      let nestedBefore = nodeBefore.lastChild && nodeBefore.lastChild.type == parent.type
      let inner = Fragment.from(nestedBefore ? itemType.create() : null)
      let slice = new Slice(Fragment.from(itemType.create(null, Fragment.from(parent.type.create(null, inner)))),
                            nestedBefore ? 3 : 1, 0)
      let before = range.start, after = range.end
      dispatch(state.tr.step(new ReplaceAroundStep(before - (nestedBefore ? 3 : 1), after,
                                                   before, after, slice, 1, true))
               .scrollIntoView())
    }
    return true
  }
}

/// Create a command that converts the list style of the selected
/// content to the given list type. Pass the schema's
/// [`ordered_list`](#schema-list.orderedList) or
/// [`bullet_list`](#schema-list.bulletList) node type as `listType`.
///
/// The selection is expanded to whole units at a single layer:
/// paragraphs that are direct children of the common container, and
/// the items of lists that are direct children of that container.
/// Selecting any text inside a list item converts the entire item, so
/// nested lists, later paragraphs in the item, inline nodes and marks
/// are all preserved with it. Ordinary paragraphs are handled as whole
/// paragraphs and each becomes a new list item (with the item type's
/// default attributes). A non-empty selection whose trailing endpoint
/// is exactly at the start of the next paragraph or item excludes that
/// block. A collapsed cursor converts the paragraph or item it is in.
///
/// All selected units become items of one new list of `listType`. If
/// the first selected unit is an item of an ordered list, the new
/// ordered list starts at that item's originally displayed number;
/// otherwise it starts at 1. Its remaining attributes take the target
/// type's defaults. Unselected parts of partially selected lists keep
/// their original type, attributes and numbering—an ordered suffix is
/// restarted at the number its first remaining item originally had.
/// At both edges, adjacent lists of the target type are merged only
/// when their other attributes are equal and, for ordered lists, the
/// next number connects exactly.
///
/// The command returns false and leaves the document untouched when
/// the selection crosses containers or parent items, includes
/// same-level blocks other than paragraphs and lists, the resulting
/// document is not allowed by the schema, or the conversion would not
/// change the document. Like the other commands in this module, it can
/// be called without a `dispatch` argument to query whether it applies.
export function convertSelectedList(listType: NodeType): Command {
  return function(state: EditorState, dispatch?: (tr: Transaction) => void) {
    let conversion = planSelectedListConversion(state, listType)
    if (!conversion) return false
    let {tr, selection, storedMarks} = conversion
    if (dispatch) {
      tr.setSelection(selection)
      if (storedMarks) tr.setStoredMarks(storedMarks)
      dispatch(tr.scrollIntoView())
    }
    return true
  }
}

interface PlannedConversion {
  tr: Transaction
  selection: Selection
  storedMarks: readonly any[] | null
}

interface EndpointUnit {
  container: Node
  unit: Node
  kind: "para" | "item"
}

interface LayerEntry {
  kind: "para" | "item" | "unsupported"
  cIndex: number
  node: Node
  list?: Node
  itemIndex?: number
  cursorStart: number
}

function isParagraphType(type: NodeType, schema: Schema) {
  return type == schema.nodes.paragraph || type.name == "paragraph"
}

function isOrderedListType(type: NodeType, schema: Schema) {
  return type == schema.nodes.ordered_list || type.name == "ordered_list"
}

function isListType(type: NodeType, schema: Schema) {
  return isOrderedListType(type, schema) || type == schema.nodes.bullet_list || type.name == "bullet_list"
}

function positionMap(doc: Node): Map<Node, number> {
  let map = new Map<Node, number>()
  doc.descendants((node, pos) => { map.set(node, pos) })
  return map
}

function firstTextblock(node: Node): Node | null {
  let found: Node | null = null
  node.descendants((child) => {
    if (child.isTextblock) { found = child; return false }
  })
  return found
}

/// Classify the unit at an endpoint position. Walks up to the deepest
/// enclosing list item (so a selection inside a nested list addresses
/// that nested item's layer), and otherwise expects the position's
/// textblock to be a plain paragraph.
function classifyEndpoint(doc: Node, pos: number, schema: Schema): EndpointUnit | null {
  let $p = doc.resolve(pos)
  for (let depth = $p.depth; depth >= 1; depth--) {
    let node = $p.node(depth)
    if (node.type == schema.nodes.list_item || node.type.name == "list_item") {
      let list = $p.node(depth - 1)
      if (!isListType(list.type, schema)) return null
      let container = depth - 1 >= 1 ? $p.node(depth - 2) : doc
      return {container, unit: node, kind: "item"}
    }
  }
  let block = $p.parent
  if (block && block.isTextblock && isParagraphType(block.type, schema)) {
    let container = $p.depth >= 1 ? $p.node($p.depth - 1) : doc
    return {container, unit: block, kind: "para"}
  }
  return null
}

/// Flatten the children of the common container into the units the
/// command operates on: paragraph children stay single units, list
/// children expand into their items, and anything else is recorded as
/// an unsupported same-level block.
function buildLayerEntries(container: Node, positions: Map<Node, number>, schema: Schema): LayerEntry[] {
  let entries: LayerEntry[] = []
  container.children.forEach((child, cIndex) => {
    if (isParagraphType(child.type, schema)) {
      entries.push({kind: "para", cIndex, node: child,
                    cursorStart: (positions.get(child) ?? 0) + 1})
    } else if (isListType(child.type, schema)) {
      child.children.forEach((item, itemIndex) => {
        let textblock = firstTextblock(item)
        let tbPos = textblock ? positions.get(textblock) : undefined
        entries.push({
          kind: "item", cIndex, node: item, list: child, itemIndex,
          cursorStart: tbPos != null ? tbPos + 1 : (positions.get(item) ?? 0) + 2
        })
      })
    } else {
      entries.push({kind: "unsupported", cIndex, node: child, cursorStart: 0})
    }
  })
  return entries
}

function sameAttrValue(a: any, b: any): boolean {
  if (a === b) return true
  if (a == null || b == null || typeof a !== "object" || typeof b !== "object") return false
  return JSON.stringify(a) === JSON.stringify(b)
}

/// Whether two adjacent lists of the same type may be merged. Ordered
/// lists additionally require every attribute except the start number
/// (`order`) to match and the left list's next number to equal the
/// right list's start number.
function listsMergeable(left: Node, right: Node, schema: Schema): boolean {
  if (left.type != right.type) return false
  let ordered = isOrderedListType(left.type, schema)
  let keys = new Set([...Object.keys(left.attrs), ...Object.keys(right.attrs)])
  for (let key of keys) {
    if (ordered && key == "order") continue
    if (!sameAttrValue(left.attrs[key], right.attrs[key])) return false
  }
  if (ordered) {
    let nextNumber = left.attrs.order + left.childCount
    if (nextNumber !== right.attrs.order) return false
  }
  return true
}

function makeListRemnant(list: Node, items: Node[], attrs: Attrs): Node {
  return list.type.create(attrs, Fragment.from(items))
}

function shiftedOrderAttrs(list: Node, firstItemIndex: number, schema: Schema): Attrs {
  if (isOrderedListType(list.type, schema))
    return {...list.attrs, order: list.attrs.order + firstItemIndex}
  return list.attrs
}

/// Merge the new target list with compatible same-type neighbors at
/// both edges. The right edge is joined first so the left boundary
/// position stays valid.
function mergeTargetEdges(tr: Transaction, target: Node, schema: Schema) {
  let positions = positionMap(tr.doc)
  let targetPos = positions.get(target)
  if (targetPos == null) return
  let $target = tr.doc.resolve(targetPos)
  let left = $target.nodeBefore
  let rightPos = targetPos + target.nodeSize
  let $right = tr.doc.resolve(rightPos)
  let right = $right.nodeAfter

  let mergeLeft = !!left && left.type == target.type && listsMergeable(left, target, schema)
  let mergeRight = !!right && right.type == target.type && listsMergeable(target, right, schema)
  if (mergeRight) tr.join(rightPos)
  if (mergeLeft) tr.join(targetPos)
}

function relocateTextPosition(textblock: Node, offset: number, positions: Map<Node, number>,
                              tr: Transaction, oldPos: number): number {
  let before = positions.get(textblock)
  if (before != null) return before + 1 + offset
  return tr.mapping.map(oldPos)
}

type SelectionRestore =
  | {kind: "text", anchorPos: number, anchorTextblock: Node, anchorOffset: number,
     headPos: number, headTextblock: Node, headOffset: number}
  | {kind: "node", node: Node}
  | {kind: "none"}

function restoreSelection(tr: Transaction, oldSelection: Selection, restore: SelectionRestore): Selection {
  let positions = positionMap(tr.doc)
  if (restore.kind === "node") {
    let pos = positions.get(restore.node)
    if (pos != null) return NodeSelection.create(tr.doc, pos)
    return oldSelection.map(tr.doc, tr.mapping)
  }
  if (restore.kind === "text") {
    let anchor = relocateTextPosition(restore.anchorTextblock, restore.anchorOffset,
                                      positions, tr, restore.anchorPos)
    let head = relocateTextPosition(restore.headTextblock, restore.headOffset,
                                    positions, tr, restore.headPos)
    return TextSelection.create(tr.doc, anchor, head)
  }
  return oldSelection.map(tr.doc, tr.mapping)
}

function planSelectedListConversion(state: EditorState, listType: NodeType): PlannedConversion | null {
  let schema = state.schema
  if (!listType || listType.schema != schema) return null

  let selection = state.selection
  let doc = state.doc
  let positions = positionMap(doc)

  // Remember the original selection so it can be recreated at the same
  // text offsets (and with the same direction) after the structural
  // change. Node selections follow their selected node.
  let restore: SelectionRestore = {kind: "none"}
  if (selection instanceof TextSelection) {
    let $anchor = doc.resolve(selection.anchor), $head = doc.resolve(selection.head)
    restore = {
      kind: "text",
      anchorPos: selection.anchor, anchorTextblock: $anchor.parent, anchorOffset: $anchor.parentOffset,
      headPos: selection.head, headTextblock: $head.parent, headOffset: $head.parentOffset
    }
  } else if (selection instanceof NodeSelection) {
    restore = {kind: "node", node: selection.node}
  }

  let loPos = Math.min(selection.anchor, selection.head)
  let hiPos = Math.max(selection.anchor, selection.head)
  let lo = classifyEndpoint(doc, loPos, schema)
  let hi = classifyEndpoint(doc, hiPos, schema)
  if (!lo || !hi || lo.container != hi.container) return null

  let entries = buildLayerEntries(lo.container, positions, schema)
  let iLo = entries.findIndex(entry => entry.node === lo.unit)
  let iHi = entries.findIndex(entry => entry.node === hi.unit)
  if (iLo < 0 || iHi < 0 || iLo > iHi) return null

  let i0 = iLo
  let i1 = iHi + 1
  // The trailing endpoint of a non-empty text selection at the very
  // start of the unit it resolves to belongs to the following block,
  // which must not be included.
  if (selection instanceof TextSelection && !selection.empty && hiPos === entries[iHi].cursorStart)
    i1 = iHi

  let chosen = entries.slice(i0, i1)
  if (!chosen.length || chosen.some(entry => entry.kind === "unsupported")) return null

  let container = lo.container
  let cStart = chosen[0].cIndex
  let cEnd = chosen[chosen.length - 1].cIndex
  let kids = container.children.slice(cStart, cEnd + 1)

  // Selected item-index ranges per affected container child. Paragraph
  // children are always consumed whole and produce no remnant.
  let itemRanges = new Map<number, {s0: number, s1: number}>()
  for (let entry of chosen) {
    if (entry.kind !== "item") continue
    let range = itemRanges.get(entry.cIndex)
    if (!range) itemRanges.set(entry.cIndex, {s0: entry.itemIndex!, s1: entry.itemIndex! + 1})
    else {
      range.s0 = Math.min(range.s0, entry.itemIndex!)
      range.s1 = Math.max(range.s1, entry.itemIndex! + 1)
    }
  }

  let itemType = listType.contentMatch.defaultType
  if (!itemType) return null

  // The items of the new target list, in selection order. Existing
  // list items are reused wholesale; paragraphs become fresh items
  // with the item type's default attributes.
  let targetItems: Node[] = []
  for (let entry of chosen) {
    if (entry.kind === "item") targetItems.push(entry.node)
    else targetItems.push(itemType.create(null, Fragment.from(entry.node)))
  }

  let targetAttrs: Attrs | null = null
  if (isOrderedListType(listType, schema)) {
    let startOrder = 1
    let first = chosen[0]
    if (first.kind === "item" && first.list && isOrderedListType(first.list.type, schema))
      startOrder = first.list.attrs.order + first.itemIndex!
    targetAttrs = {order: startOrder}
  }
  let target = listType.create(targetAttrs, Fragment.from(targetItems))

  // Build the replacement sequence for the whole affected child
  // range: an optional prefix remnant of the first cut list, the new
  // target list, and an optional suffix remnant of the last cut list
  // (with its ordered numbering shifted to the first remaining item).
  let replacement: Node[] = []
  let firstKid = kids[0]
  let firstRange = itemRanges.get(cStart)
  if (isListType(firstKid.type, schema) && firstRange && firstRange.s0 > 0)
    replacement.push(makeListRemnant(firstKid, firstKid.children.slice(0, firstRange.s0), firstKid.attrs))
  replacement.push(target)

  let lastKid = kids[kids.length - 1]
  let lastRange = itemRanges.get(cEnd)
  if (cEnd === cStart) {
    if (isListType(firstKid.type, schema) && lastRange && lastRange.s1 < firstKid.childCount)
      replacement.push(makeListRemnant(firstKid, firstKid.children.slice(lastRange.s1),
                                       shiftedOrderAttrs(firstKid, lastRange.s1, schema)))
  } else if (isListType(lastKid.type, schema) && lastRange && lastRange.s1 < lastKid.childCount) {
    replacement.push(makeListRemnant(lastKid, lastKid.children.slice(lastRange.s1),
                                     shiftedOrderAttrs(lastKid, lastRange.s1, schema)))
  }

  let replacementFragment = Fragment.from(replacement)
  if (!container.canReplace(cStart, cEnd + 1, replacementFragment)) return null
  for (let node of replacement) {
    try { node.check() } catch { return null }
  }

  let tr = state.tr
  let from = positions.get(kids[0])!
  let lastKidPos = positions.get(kids[kids.length - 1])!
  let to = lastKidPos + kids[kids.length - 1].nodeSize
  try {
    tr.replaceWith(from, to, replacementFragment)
    mergeTargetEdges(tr, target, schema)
    tr.doc.check()
  } catch {
    return null
  }

  // Nothing changed structurally: report failure so the command sends
  // no transaction and leaves the current selection untouched.
  if (tr.doc.eq(doc)) return null

  let restoredSelection = restoreSelection(tr, selection, restore)
  return {tr, selection: restoredSelection, storedMarks: state.storedMarks}
}
