import {findWrapping, liftTarget, canSplit, ReplaceAroundStep, ReplaceStep, canJoin} from "prosemirror-transform"
import {Slice, Fragment, Node, Mark, NodeSpec, DOMOutputSpec, NodeType, Attrs, NodeRange, ResolvedPos} from "prosemirror-model"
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

function isListNode(node: Node): boolean {
  let name = node.type.name
  return name == "ordered_list" || name == "bullet_list"
}

function isListItemNode(node: Node): boolean {
  return node.type.name == "list_item"
}

function isOrderedListType(type: NodeType): boolean {
  return type.name == "ordered_list" && "order" in (type as any).attrs
}

function defaultAttrsOf(type: NodeType): Attrs {
  return Object.assign({}, (type as any).defaultAttrs)
}

// One selected sibling block: either a list item (with the list it
// belongs to and its index in that list) or a plain textblock.
type ConvertBlock = {node: Node, list: Node | null, indexInList: number}

/// Returns a command that converts the blocks touched by the
/// selection into a single list of the given type. Pass it the
/// schema's [`ordered_list`](#schema-list.orderedList) or
/// [`bullet_list`](#schema-list.bulletList) node type.
///
/// The selection covers a consecutive run of sibling blocks in one
/// container: paragraphs, whole lists, or list items in a single
/// list. Selecting part of a paragraph or item processes the whole
/// block; a collapsed selection processes the paragraph or item
/// around the cursor. When the end of a non-empty selection sits
/// exactly at the start of the next paragraph or item, that block is
/// not included. Only the selected level is changed—nested lists,
/// paragraphs following the first one inside an item, inline images,
/// and text marks all stay with their original item.
///
/// The command refuses (returns `false` and dispatches nothing) when
/// the range crosses containers or includes a block that is neither a
/// paragraph nor a list, or when the schema does not allow the
/// resulting structure. Paragraphs become list items with the item
/// type's default attributes. When the first selected block comes
/// from an ordered list, the new ordered list starts at the number
/// that item was displaying, otherwise it starts at 1; the new list's
/// other attributes come from the target type's defaults.
/// Unselected list fragments on either side keep their original
/// type, attributes, and numbering.
///
/// Adjacent lists of the target type are only merged when their other
/// attributes match and, for ordered lists, the numbering continues
/// exactly. As with the other commands, calling this without
/// `dispatch` only queries whether the conversion is possible, and a
/// conversion that would leave the document unchanged is reported as
/// not possible.
export function convertSelectedList(listType: NodeType): Command {
  return function(state: EditorState, dispatch?: (tr: Transaction) => void) {
    let tr = buildConvertTransaction(state, listType)
    if (!tr) return false
    if (dispatch) dispatch(tr.scrollIntoView())
    return true
  }
}

function buildConvertTransaction(state: EditorState, listType: NodeType): Transaction | null {
  let selection = state.selection, {$from, $to} = selection
  let range = $from.blockRange($to)
  if (!range) return null
  let depth = range.depth
  // When the range converges on a single list item (a collapsed cursor
  // in it, or a selection between blocks of one item), move up to the
  // list that contains it; the whole item is then the unit processed.
  let singleItem = isListItemNode($from.node(depth))
  if (singleItem) depth--
  if (depth < 0) return null

  let parent = $from.node(depth)
  let insideList = isListNode(parent)
  // Reject endpoints that enter a list nested below the converted
  // level. At container level an endpoint may sit at most one list deep
  // (inside a selected sibling list); inside a list itself it may not
  // enter any nested list, since that would cross parent items. A
  // range that converged on a single item is always within that item.
  if (!singleItem &&
      (!endpointLevelOk($from, depth, insideList) || !endpointLevelOk($to, depth, insideList)))
    return null
  let startIndex = $from.index(depth)
  let endIndex = selection.empty ? startIndex + 1 : $to.indexAfter(depth)
  // A non-empty selection whose end points exactly at the start of the
  // following sibling does not include that sibling.
  if (!selection.empty && endIndex > startIndex && atBlockStart($to, depth, parent, endIndex - 1))
    endIndex--
  if (startIndex >= endIndex) return null

  let blocks: ConvertBlock[] = []
  for (let i = startIndex; i < endIndex; i++) {
    let child = parent.child(i)
    if (insideList) {
      if (!isListItemNode(child)) return null
      blocks.push({node: child, list: parent, indexInList: i})
    } else if (isListNode(child)) {
      for (let j = 0; j < child.childCount; j++) {
        let item = child.child(j)
        if (!isListItemNode(item)) return null
        blocks.push({node: item, list: child, indexInList: j})
      }
    } else if (child.isTextblock) {
      blocks.push({node: child, list: null, indexInList: -1})
    } else {
      return null
    }
  }

  let itemType = listItemTypeFor(listType)
  if (!itemType) return null

  // Build the target items. Existing items keep their attributes and
  // subtrees; paragraphs are placed into fresh default items. Each
  // entry remembers the block its item was derived from so the
  // selection can be moved onto the same text afterwards.
  let itemSources: {item: Node, block: ConvertBlock}[] = []
  for (let block of blocks) {
    if (block.list) {
      if (block.node.type != itemType) return null
      itemSources.push({item: block.node, block})
    } else {
      let item = makeItemFromBlock(itemType, block.node)
      if (!item) return null
      itemSources.push({item, block})
    }
  }
  let items = itemSources.map(entry => entry.item)
  let first = blocks[0]
  let listAttrs: Attrs = defaultAttrsOf(listType)
  if (isOrderedListType(listType) && first.list && isOrderedListType(first.list.type))
    listAttrs.order = (first.list.attrs.order as number) + first.indexInList
  if (!listType.validContent(Fragment.from(items))) return null
  let newList = listType.create(listAttrs, Fragment.from(items))

  // The replacement is assembled in the container of the selected
  // blocks: for a selection inside a list, the original list is split
  // into its unselected fragments around the new list.
  let workDepth = insideList ? depth - 1 : depth
  if (workDepth < 0) return null
  let container = $from.node(workDepth)
  let containerStart = insideList ? $from.index(workDepth) : startIndex
  let count = insideList ? 1 : endIndex - startIndex

  let segments: Node[] = insideList
      ? splitListAround(parent, startIndex, endIndex, newList)
      : [newList]
  let fromIndex = containerStart, toIndex = containerStart + count
  let left = fromIndex ? container.child(fromIndex - 1) : null
  let right = toIndex < container.childCount ? container.child(toIndex) : null

  // Include neighboring target-type lists when they can be joined,
  // then fold every adjacent pair of compatible lists together. This
  // also re-joins the fragments produced when splitting a list of the
  // target type, so a same-type conversion collapses into a no-op.
  let nodes: Node[] = []
  if (left && canMergeLists(left, segments[0], listType)) {
    nodes.push(left)
    fromIndex--
  }
  nodes.push(...segments)
  if (right && canMergeLists(segments[segments.length - 1], right, listType)) {
    nodes.push(right)
    toIndex++
  }
  let replacement = foldAdjacentLists(nodes, listType)
  if (!container.canReplace(fromIndex, toIndex, Fragment.from(replacement))) return null

  // A conversion producing an identical sequence of siblings does
  // nothing.
  if (sameSiblings(container, fromIndex, toIndex, replacement)) return null

  let replaceFrom = positionOf($from, workDepth, fromIndex)
  let replaceTo = positionOf($from, workDepth, toIndex)
  let tr = state.tr
  let result = tr.maybeStep(new ReplaceStep(replaceFrom, replaceTo,
                                            new Slice(Fragment.from(replacement), 0, 0)))
  if (result.failed || !tr.docChanged) return null

  mapConvertSelection(tr, selection, state.storedMarks, itemSources)
  return tr
}

// Reject endpoints that enter a list nested below the converted
// level. At container level (`insideList` false) an endpoint may sit at
// most one list below the container—inside a selected sibling list.
// Within a list itself it may not enter any nested list, since that
// would cross a parent item.
function endpointLevelOk($pos: ResolvedPos, depth: number, insideList: boolean): boolean {
  let listDepth = 0
  for (let d = depth + 1; d <= $pos.depth; d++)
    if (isListNode($pos.node(d))) listDepth++
  return listDepth <= (insideList ? 0 : 1)
}

// True when `$pos` points at the start of the sibling with the given
// index (directly inside the node at `depth`). A selection at the start
// of a list item resolves into its first paragraph at offset zero, so
// that counts; an offset-zero position in a later block nested inside
// the same item does not.
function atBlockStart($pos: ResolvedPos, depth: number, parent: Node, index: number): boolean {
  if ($pos.depth <= depth || $pos.parentOffset != 0) return false
  if ($pos.node(depth + 1) != parent.child(index)) return false
  // From the sibling down to the resolved block, every step has to
  // enter a first child; otherwise the position sits inside the
  // sibling rather than at its start.
  for (let d = depth + 1; d < $pos.depth; d++)
    if ($pos.index(d) != 0) return false
  return true
}

// Whether two adjacent lists may be joined: same target type, equal
// attributes apart from `order`, and—for ordered lists—numbering that
// continues exactly.
function canMergeLists(a: Node, b: Node, listType: NodeType): boolean {
  if (a.type != listType || b.type != listType) return false
  for (let name of Object.keys((listType as any).attrs)) {
    if (name == "order") continue
    if (a.attrs[name] !== b.attrs[name]) return false
  }
  if (!isOrderedListType(listType)) return true
  return (a.attrs.order as number) + a.childCount == (b.attrs.order as number)
}

// Merge every adjacent pair of joinable list nodes, keeping the left
// node's attributes (its `order` is the one that counts).
function foldAdjacentLists(nodes: Node[], listType: NodeType): Node[] {
  let result: Node[] = []
  for (let node of nodes) {
    let last = result[result.length - 1]
    if (last && canMergeLists(last, node, listType))
      result[result.length - 1] = listType.create(last.attrs, last.content.append(node.content))
    else
      result.push(node)
  }
  return result
}

// Split a list into its unselected left fragment, the replacement
// list, and the unselected right fragment with numbering adjusted so
// the surviving items keep their original displayed numbers.
function splitListAround(parent: Node, startIndex: number, endIndex: number, newList: Node): Node[] {
  let result: Node[] = []
  if (startIndex > 0) {
    let leftItems = parent.content.cut(0, childOffset(parent, startIndex))
    result.push(parent.type.create(parent.attrs, leftItems))
  }
  result.push(newList)
  if (endIndex < parent.childCount) {
    let attrs: Attrs = Object.assign({}, parent.attrs)
    if (isOrderedListType(parent.type)) attrs.order = (parent.attrs.order as number) + endIndex
    let rightItems = parent.content.cut(childOffset(parent, endIndex))
    result.push(parent.type.create(attrs, rightItems))
  }
  return result
}

function childOffset(parent: Node, index: number): number {
  let offset = 0
  for (let i = 0; i < index; i++) offset += parent.child(i).nodeSize
  return offset
}

// Absolute position directly before the child with `index` in the
// container at `depth`.
function positionOf($from: ResolvedPos, depth: number, index: number): number {
  let pos = $from.start(depth)
  let container = $from.node(depth)
  for (let i = 0; i < index; i++) pos += container.child(i).nodeSize
  return pos
}

// Compare the current sibling range with the replacement, so that a
// conversion producing an identical document is reported as no-op.
function sameSiblings(container: Node, fromIndex: number, toIndex: number, replacement: Node[]): boolean {
  if (toIndex - fromIndex != replacement.length) return false
  for (let i = 0; i < replacement.length; i++)
    if (!container.child(fromIndex + i).eq(replacement[i])) return false
  return true
}

function listItemTypeFor(listType: NodeType): NodeType | null {
  let itemType = listType.schema.nodes.list_item
  if (!itemType || !listType.contentMatch.matchType(itemType)) return null
  return itemType
}

// Wrap a non-list block (a textblock) into a fresh default list item,
// reusing the block itself so its inline content and marks survive.
function makeItemFromBlock(itemType: NodeType, block: Node): Node | null {
  if (itemType.validContent(Fragment.from(block))) return itemType.create(null, block)
  let filled = itemType.createAndFill(null, block.content)
  return filled && itemType.validContent(filled.content) ? filled : null
}

// Records that a target item was derived from a selected block.
type ItemSource = {item: Node, block: ConvertBlock}

// Move the selection through the replacement step, keeping it on the
// same text (and the same direction) or inline node. Reused item and
// inline nodes keep their identity; paragraphs are re-wrapped but
// their inline content is reused as well.
function mapConvertSelection(tr: Transaction, selection: Selection, storedMarks: readonly Mark[] | null,
                             itemSources: ItemSource[]) {
  if (selection instanceof NodeSelection) {
    let target = findNodePosition(tr.doc, selection.node)
    if (target != null) {
      tr.setSelection(new NodeSelection(tr.doc.resolve(target)))
    } else {
      tr.setSelection(Selection.near(tr.doc.resolve(tr.mapping.map(selection.anchor))))
      if (selection.empty && storedMarks) tr.setStoredMarks(storedMarks)
    }
    return
  }

  let anchor = mapEndpoint(tr.doc, selection.$anchor, itemSources)
  let head = mapEndpoint(tr.doc, selection.$head, itemSources)
  // An endpoint that lies in an excluded neighboring block is not part
  // of the converted items, but its block typically survives unchanged
  // in an adjacent list fragment and can still be found by identity.
  if (anchor == null) anchor = mapExcludedEndpoint(tr.doc, selection.$anchor)
  if (head == null) head = mapExcludedEndpoint(tr.doc, selection.$head)
  // As a last resort use the step mapping for an endpoint whose block
  // really did disappear.
  let $anchor = tr.doc.resolve(anchor != null ? anchor : tr.mapping.map(selection.anchor))
  let $head = tr.doc.resolve(head != null ? head : tr.mapping.map(selection.head))
  if ($anchor.parent.inlineContent && $head.parent.inlineContent) {
    tr.setSelection(new TextSelection($anchor, $head))
    if (selection.empty && storedMarks) tr.setStoredMarks(storedMarks)
    return
  }
  tr.setSelection(TextSelection.between($anchor, $head))
  if (selection.empty && storedMarks) tr.setStoredMarks(storedMarks)
}

// Map an endpoint in a block that was not converted: its textblock is
// reused unchanged in a surviving neighboring fragment, so locate it
// by identity and keep the same offset within it.
function mapExcludedEndpoint(doc: Node, $old: ResolvedPos): number | null {
  let blockPos = findNodePosition(doc, $old.parent)
  if (blockPos == null) return null
  return blockPos + 1 + Math.min($old.parentOffset, $old.parent.content.size)
}

// Map one text-selection endpoint to the equivalent offset in the
// textblock that replaced its original block in the new document.
// Both reused items and re-wrapped paragraphs keep the original
// textblock node's identity, so it can be located directly.
function mapEndpoint(doc: Node, $old: ResolvedPos, itemSources: ItemSource[]): number | null {
  let oldBlock = $old.parent, offset = $old.parentOffset
  for (let {item} of itemSources) {
    let itemPos = findNodePosition(doc, item)
    if (itemPos == null) continue
    let blockPos = findNodePositionInRange(doc, itemPos, itemPos + item.nodeSize, oldBlock)
    if (blockPos != null) return blockPos + 1 + Math.min(offset, oldBlock.content.size)
  }
  return null
}

// Locate a node (compared by identity) anywhere in the document.
function findNodePosition(doc: Node, target: Node): number | null {
  return findNodePositionInRange(doc, 0, doc.content.size, target)
}

function findNodePositionInRange(doc: Node, from: number, to: number, target: Node): number | null {
  let found: number | null = null
  doc.nodesBetween(from, to, (node, pos) => {
    if (found != null) return false
    if (node == target) { found = pos; return false }
  })
  return found
}
