import RopeSequence from "rope-sequence"
import {Mapping, Step, StepMap, Transform} from "prosemirror-transform"
import {Plugin, Command, PluginKey, EditorState, Transaction, SelectionBookmark} from "prosemirror-state"

// ProseMirror's history isn't simply a way to roll back to a previous
// state, because ProseMirror supports applying changes without adding
// them to the history (for example during collaboration).
//
// To this end, each 'Branch' (one for the undo history and one for
// the redo history) keeps an array of 'Items', which can optionally
// hold a step (an actual undoable change), and always hold a position
// map (which is needed to move changes below them to apply to the
// current document).
//
// An item that has both a step and a selection bookmark is the start
// of an 'event' — a group of changes that will be undone or redone at
// once. (It stores only the bookmark, since that way we don't have to
// provide a document until the selection is actually applied, which
// is useful when compressing.)
//
// When the plugin is created with `branching: true`, the undo history
// is additionally kept as a tree of 'HistNode's. Every history event
// is an edge ('HistEdge') in that tree, and editing again after
// undoing grows a new branch instead of discarding the old redo path.
// Each edge stores the same kind of item ropes as a linear branch —
// one rope that undoes the event and one that redoes it — so that
// position mapping keeps working through mirror-aware 'Mapping's
// rather than through stored documents. Edges never hold a document.

// Used to schedule history compression
const max_empty_items = 500

class Branch {
  constructor(readonly items: RopeSequence<Item>, readonly eventCount: number) {}

  // Pop the latest event off the branch's history and apply it
  // to a document transform.
  popEvent(state: EditorState, preserveItems: boolean) {
    if (this.eventCount == 0) return null

    let end = this.items.length
    for (;; end--) {
      let next = this.items.get(end - 1)
      if (next.selection) { --end; break }
    }

    let remap: Mapping | undefined, mapFrom: number | undefined
    if (preserveItems) {
      remap = this.remapping(end, this.items.length)
      mapFrom = remap.maps.length
    }
    let transform = state.tr
    let selection: SelectionBookmark | undefined, remaining: Branch | undefined
    let addAfter: Item[] = [], addBefore: Item[] = []

    this.items.forEach((item, i) => {
      if (!item.step) {
        if (!remap) {
          remap = this.remapping(end, i + 1)
          mapFrom = remap.maps.length
        }
        mapFrom!--
        addBefore.push(item)
        return
      }

      if (remap) {
        addBefore.push(new Item(item.map))
        let step = item.step.map(remap.slice(mapFrom)), map

        if (step && transform.maybeStep(step).doc) {
          map = transform.mapping.maps[transform.mapping.maps.length - 1]
          addAfter.push(new Item(map, undefined, undefined, addAfter.length + addBefore.length))
        }
        mapFrom!--
        if (map) remap.appendMap(map, mapFrom)
      } else {
        transform.maybeStep(item.step)
      }

      if (item.selection) {
        selection = remap ? item.selection.map(remap.slice(mapFrom)) : item.selection
        remaining = new Branch(this.items.slice(0, end).append(addBefore.reverse().concat(addAfter)), this.eventCount - 1)
        return false
      }
    }, this.items.length, 0)

    return {remaining: remaining!, transform, selection: selection!}
  }

  // Create a new branch with the given transform added.
  addTransform(transform: Transform, selection: SelectionBookmark | undefined,
               histOptions: Required<HistoryOptions>, preserveItems: boolean) {
    let newItems = [], eventCount = this.eventCount
    let oldItems = this.items, lastItem = !preserveItems && oldItems.length ? oldItems.get(oldItems.length - 1) : null

    for (let i = 0; i < transform.steps.length; i++) {
      let step = transform.steps[i].invert(transform.docs[i])
      let item = new Item(transform.mapping.maps[i], step, selection), merged
      if (merged = lastItem && lastItem.merge(item)) {
        item = merged
        if (i) newItems.pop()
        else oldItems = oldItems.slice(0, oldItems.length - 1)
      }
      newItems.push(item)
      if (selection) {
        eventCount++
        selection = undefined
      }
      if (!preserveItems) lastItem = item
    }
    let overflow = eventCount - histOptions.depth
    if (overflow > DEPTH_OVERFLOW) {
      oldItems = cutOffEvents(oldItems, overflow)
      eventCount -= overflow
    }
    return new Branch(oldItems.append(newItems), eventCount)
  }

  remapping(from: number, to: number): Mapping {
    let maps = new Mapping
    this.items.forEach((item, i) => {
      let mirrorPos = item.mirrorOffset != null && i - item.mirrorOffset >= from
          ? maps.maps.length - item.mirrorOffset : undefined
      maps.appendMap(item.map, mirrorPos)
    }, from, to)
    return maps
  }

  addMaps(array: readonly StepMap[]) {
    if (this.eventCount == 0) return this
    return new Branch(this.items.append(array.map(map => new Item(map))), this.eventCount)
  }

  // When the collab module receives remote changes, the history has
  // to know about those, so that it can adjust the steps that were
  // rebased on top of the remote changes, and include the position
  // maps for the remote changes in its array of items.
  rebased(rebasedTransform: Transform, rebasedCount: number) {
    if (!this.eventCount) return this

    let rebasedItems: Item[] = [], start = Math.max(0, this.items.length - rebasedCount)

    let mapping = rebasedTransform.mapping
    let newUntil = rebasedTransform.steps.length
    let eventCount = this.eventCount
    this.items.forEach(item => { if (item.selection) eventCount-- }, start)

    let iRebased = rebasedCount
    this.items.forEach(item => {
      let pos = mapping.getMirror(--iRebased)
      if (pos == null) return
      newUntil = Math.min(newUntil, pos)
      let map = mapping.maps[pos]
      if (item.step) {
        let step = rebasedTransform.steps[pos].invert(rebasedTransform.docs[pos])
        let selection = item.selection && item.selection.map(mapping.slice(iRebased + 1, pos))
        if (selection) eventCount++
        rebasedItems.push(new Item(map, step, selection))
      } else {
        rebasedItems.push(new Item(map))
      }
    }, start)

    let newMaps = []
    for (let i = rebasedCount; i < newUntil; i++)
      newMaps.push(new Item(mapping.maps[i]))
    let items = this.items.slice(0, start).append(newMaps).append(rebasedItems)
    let branch = new Branch(items, eventCount)

    if (branch.emptyItemCount() > max_empty_items)
      branch = branch.compress(this.items.length - rebasedItems.length)
    return branch
  }

  emptyItemCount() {
    let count = 0
    this.items.forEach(item => { if (!item.step) count++ })
    return count
  }

  // Compressing a branch means rewriting it to push the air (map-only
  // items) out. During collaboration, these naturally accumulate
  // because each remote change adds one. The `upto` argument is used
  // to ensure that only the items below a given level are compressed,
  // because `rebased` relies on a clean, untouched set of items in
  // order to associate old items with rebased steps.
  compress(upto = this.items.length) {
    let remap = this.remapping(0, upto), mapFrom = remap.maps.length
    let items: Item[] = [], events = 0
    this.items.forEach((item, i) => {
      if (i >= upto) {
        items.push(item)
        if (item.selection) events++
      } else if (item.step) {
        let step = item.step.map(remap.slice(mapFrom)), map = step && step.getMap()
        mapFrom--
        if (map) remap.appendMap(map, mapFrom)
        if (step) {
          let selection = item.selection && item.selection.map(remap.slice(mapFrom))
          if (selection) events++
          let newItem = new Item(map!.invert(), step, selection), merged, last = items.length - 1
          if (merged = items.length && items[last].merge(newItem))
            items[last] = merged
          else
            items.push(newItem)
        }
      } else if (item.map) {
        mapFrom--
      }
    }, this.items.length, 0)
    return new Branch(RopeSequence.from(items.reverse()), events)
  }

  static empty = new Branch(RopeSequence.empty, 0)
}

function cutOffEvents(items: RopeSequence<Item>, n: number) {
  let cutPoint: number | undefined
  items.forEach((item, i) => {
    if (item.selection && (n-- == 0)) {
      cutPoint = i
      return false
    }
  })
  return items.slice(cutPoint!)
}

class Item {
  constructor(
    // The (forward) step map for this item.
    readonly map: StepMap,
    // The inverted step
    readonly step?: Step,
    // If this is non-null, this item is the start of a group, and
    // this selection is the starting selection for the group (the one
    // that was active before the first step was applied)
    readonly selection?: SelectionBookmark,
    // If this item is the inverse of a previous mapping on the stack,
    // this points at the inverse's offset
    readonly mirrorOffset?: number
  ) {}

  merge(other: Item) {
    if (this.step && other.step && !other.selection) {
      let step = other.step.merge(this.step)
      if (step) return new Item(step.getMap().invert(), step, this.selection)
    }
  }
}

// --- Branching history tree -------------------------------------------------

// A node in the undo-history tree. The root represents the state at
// the start of the tracked history; every edge (a `HistEdge`) is one
// undoable event. The current node is the node corresponding to the
// document the editor is currently showing.
class HistNode {
  // Edges leading away from this node (redoable alternatives), in
  // creation order.
  edges: HistEdge[] = []
  // Outgoing edge used by the default `redo` command.
  preferred: HistEdge | null = null
  // Distance in events from the tree root.
  depth = 0
  // Edge by which this node is reached from its parent (null on root).
  parentEdge: HistEdge | null = null
}

class HistEdge {
  constructor(
    // Node this edge leaves from.
    public from: HistNode,
    // Node reached by redoing the event.
    public to: HistNode,
    // Stable identifier of the redo alternative at `from`.
    readonly id: number,
    // Forward steps that apply the event, in order. They are recorded
    // in the coordinates of the document at `from`; when an external
    // (non-history) change moves the document underneath a hidden edge,
    // the steps are moved with plain position mapping rather than by
    // storing a document.
    public steps: Step[],
    // Inverted steps that undo the event, in forward order. Undo
    // applies them last-to-first. They live in the coordinates of the
    // document at `to`.
    public revSteps: Step[],
    // Selection active before the event (restored when the event is
    // undone), in `from` coordinates.
    public startSel: SelectionBookmark,
    // Selection active after the event (restored when the event is
    // redone), in `to` coordinates.
    public endSel: SelectionBookmark
  ) {}
}

// Wrapper for the tree identity. A new wrapper (with a new root) is
// created on every structural or coordinate change, so history states
// stay persistent: an old state's branch positions are never disturbed
// by building (and possibly discarding) a later state.
class HistTree {
  constructor(public root: HistNode, public nextId: number) {}
}

// Persistently clone a tree, structurally copying every node and edge
// (ids and depths preserved) and recording old→new identities in the
// returned maps. When `adjust` is given, each edge's steps and
// bookmarks are rewritten through it; otherwise the edges are copied
// unchanged.
function cloneTree(tree: HistTree,
                   adjust: ((edge: HistEdge) => {steps: Step[], revSteps: Step[],
                                                 startSel: SelectionBookmark, endSel: SelectionBookmark}) | null) {
  let nodeMap = new Map<HistNode, HistNode>, edgeMap = new Map<HistEdge, HistEdge>
  let cloneNode = (node: HistNode): HistNode => {
    let copy = new HistNode()
    copy.depth = node.depth
    nodeMap.set(node, copy)
    let edges: HistEdge[] = []
    for (let edge of node.edges) {
      let adjusted = adjust ? adjust(edge) : null
      let edgeCopy = new HistEdge(copy, null!, edge.id,
                                  adjusted ? adjusted.steps : edge.steps.slice(),
                                  adjusted ? adjusted.revSteps : edge.revSteps.slice(),
                                  adjusted ? adjusted.startSel : edge.startSel,
                                  adjusted ? adjusted.endSel : edge.endSel)
      edgeMap.set(edge, edgeCopy)
      let child = cloneNode(edge.to)
      edgeCopy.to = child
      child.parentEdge = edgeCopy
      edges.push(edgeCopy)
    }
    copy.edges = edges
    if (node.preferred) {
      let index = node.edges.indexOf(node.preferred)
      copy.preferred = index < 0 ? null : edges[index]
    }
    return copy
  }
  return {tree: new HistTree(cloneNode(tree.root), tree.nextId), nodeMap, edgeMap}
}

// Persistently move every edge in the tree through a document
// transformation's position maps. This is used only for external
// (non-history) changes — an `addToHistory: false` edit or a remote
// collab change — which really happen in the current document and are
// shared by every branch, so all redoable alternatives must follow
// them. History edits themselves never remap sibling branches: each
// edge keeps the coordinates of its source node. Steps the mapping
// deletes entirely are dropped, the same way the collab rebase logic
// drops them. No edge ever holds a full document.
function remapWholeTree(tree: HistTree, current: HistNode, mapping: Mapping) {
  let result = cloneTree(tree, edge => {
    let steps: Step[] = [], revSteps: Step[] = []
    for (let step of edge.steps) {
      let mapped = step.map(mapping)
      if (mapped) steps.push(mapped)
    }
    for (let step of edge.revSteps) {
      let mapped = step.map(mapping)
      if (mapped) revSteps.push(mapped)
    }
    return {steps, revSteps, startSel: edge.startSel.map(mapping), endSel: edge.endSel.map(mapping)}
  })
  return {tree: result.tree, current: result.nodeMap.get(current)!}
}

// The value of the state field that tracks undo/redo history for that
// state. Will be stored in the plugin state when the history plugin
// is active.
//
// In linear mode `tree` is null and the value behaves exactly like
// the classic two-stack history. In branching mode `tree` holds the
// event tree while `done`/`undone` mirror the items along the current
// active path (so selective undo and collab rebasing keep working).
class HistoryState {
  constructor(
    readonly done: Branch,
    readonly undone: Branch,
    readonly prevRanges: readonly number[] | null,
    readonly prevTime: number,
    readonly prevComposition: number,
    readonly tree: HistTree | null = null,
    readonly current: HistNode | null = null
  ) {}
}

const DEPTH_OVERFLOW = 20

// Record a transformation in undo history.
function applyTransaction(history: HistoryState, state: EditorState, tr: Transaction, options: Required<HistoryOptions>) {
  let historyTr = tr.getMeta(historyKey), rebased
  if (historyTr) return historyTr.historyState

  if (tr.getMeta(closeHistoryKey)) history = new HistoryState(history.done, history.undone, null, 0, -1,
                                                               history.tree, history.current)

  let appended = tr.getMeta("appendedTransaction")

  if (tr.steps.length == 0) {
    return history
  } else if (appended && appended.getMeta(historyKey)) {
    if (appended.getMeta(historyKey).redo)
      return new HistoryState(history.done.addTransform(tr, undefined, options, mustPreserveItems(state)),
                              history.undone, rangesFor(tr.mapping.maps),
                              history.prevTime, history.prevComposition, history.tree, history.current)
    else
      return new HistoryState(history.done, history.undone.addTransform(tr, undefined, options, mustPreserveItems(state)),
                              null, history.prevTime, history.prevComposition, history.tree, history.current)
  } else if (tr.getMeta("addToHistory") !== false && !(appended && appended.getMeta("addToHistory") === false)) {
    // Group transforms that occur in quick succession into one event.
    let composition = tr.getMeta("composition")
    let newGroup = history.prevTime == 0 ||
      (!appended && history.prevComposition != composition &&
       (history.prevTime < (tr.time || 0) - options.newGroupDelay || !isAdjacentTo(tr, history.prevRanges!)))
    let prevRanges = appended ? mapRanges(history.prevRanges!, tr.mapping) : rangesFor(tr.mapping.maps)
    let done = history.done.addTransform(tr, newGroup ? state.selection.getBookmark() : undefined,
                                         options, mustPreserveItems(state))
    if (history.tree)
      return branchRecord(history, state, tr, done, prevRanges, composition, newGroup)
    return new HistoryState(done, Branch.empty, prevRanges, tr.time,
                            composition == null ? history.prevComposition : composition)
  } else if (rebased = tr.getMeta("rebased")) {
    // Used by the collab module to tell the history that some of its
    // content has been rebased.
    let remapped = history.tree && remapWholeTree(history.tree, history.current!, tr.mapping)
    return new HistoryState(history.done.rebased(tr, rebased),
                            history.undone.rebased(tr, rebased),
                            mapRanges(history.prevRanges!, tr.mapping), history.prevTime, history.prevComposition,
                            remapped && remapped.tree, remapped ? remapped.current : history.current)
  } else {
    // An edit outside the history (addToHistory: false, or a remote
    // change): apply to the document immediately and move all hidden
    // branches' steps and bookmarks along with it.
    let remapped = history.tree && remapWholeTree(history.tree, history.current!, tr.mapping)
    return new HistoryState(history.done.addMaps(tr.mapping.maps),
                            history.undone.addMaps(tr.mapping.maps),
                            mapRanges(history.prevRanges!, tr.mapping), history.prevTime, history.prevComposition,
                            remapped && remapped.tree, remapped ? remapped.current : history.current)
  }
}

function isAdjacentTo(transform: Transform, prevRanges: readonly number[]) {
  if (!prevRanges) return false
  if (!transform.docChanged) return true
  let adjacent = false
  transform.mapping.maps[0].forEach((start, end) => {
    for (let i = 0; i < prevRanges.length; i += 2)
      if (start <= prevRanges[i + 1] && end >= prevRanges[i])
        adjacent = true
  })
  return adjacent
}

function rangesFor(maps: readonly StepMap[]) {
  let result: number[] = []
  for (let i = maps.length - 1; i >= 0 && result.length == 0; i--)
    maps[i].forEach((_from, _to, from, to) => result.push(from, to))
  return result
}

function mapRanges(ranges: readonly number[], mapping: Mapping) {
  if (!ranges) return null
  let result = []
  for (let i = 0; i < ranges.length; i += 2) {
    let from = mapping.map(ranges[i], 1), to = mapping.map(ranges[i + 1], -1)
    if (from <= to) result.push(from, to)
  }
  return result
}

// Apply the latest event from one branch to the document and shift the event
// onto the other branch.
function histTransaction(history: HistoryState, state: EditorState, redo: boolean): Transaction | null {
  let preserveItems = mustPreserveItems(state)
  let histOptions = (historyKey.get(state)!.spec as any).config as Required<HistoryOptions>

  if (history.tree) {
    if (redo) {
      let edge = history.current!.preferred
      if (!edge) return null
      return branchRedoTransaction(history, state, edge, histOptions, preserveItems)
    }
    let edge = history.current!.parentEdge
    if (!edge) return null
    return branchUndoTransaction(history, state, edge, histOptions, preserveItems)
  }

  let pop = (redo ? history.undone : history.done).popEvent(state, preserveItems)
  if (!pop) return null

  let selection = pop.selection!.resolve(pop.transform.doc)
  let added = (redo ? history.done : history.undone).addTransform(pop.transform, state.selection.getBookmark(),
                                                                  histOptions, preserveItems)

  let newHist = new HistoryState(redo ? added : pop.remaining, redo ? pop.remaining : added, null, 0, -1)
  return pop.transform.setSelection(selection).setMeta(historyKey, {redo, historyState: newHist})
}

// --- Branching tree operations ----------------------------------------------

// Add the event(s) of `tr` to the tree, either extending the active
// event (continuation of the current edge) or growing a new edge (a
// new event, possibly a new branch). History edits never move the
// existing edges — each edge keeps the coordinates of its source node,
// and the new edge is recorded directly in the current node's frame.
// Undoing resets the grouping clock, so the first edit after an undo
// always lands as a new edge, even when it is adjacent to the undone
// event, happens immediately, or belongs to the same composition.
function branchRecord(history: HistoryState, state: EditorState, tr: Transaction,
                      done: Branch, prevRanges: readonly number[], composition: number | null | undefined,
                      newGroup: boolean): HistoryState {
  let startBookmark = state.selection.getBookmark()
  let endBookmark = tr.selection.getBookmark()
  let revSteps: Step[] = []
  for (let i = 0; i < tr.steps.length; i++)
    revSteps.push(tr.steps[i].invert(tr.docs[i]))

  // Clone for persistence; positions of existing edges are unchanged.
  let {tree, nodeMap, edgeMap} = cloneTree(history.tree!, null)
  let current = nodeMap.get(history.current!)!

  let target: HistNode
  if (!newGroup && current.parentEdge) {
    // Continue the active event on the edge leading into the current
    // node: append the new native steps to it.
    let edge = edgeMap.get(history.current!.parentEdge!)!
    edge.steps.push(...tr.steps)
    edge.revSteps.push(...revSteps)
    edge.endSel = endBookmark
    target = current
  } else {
    // A new event. At a node with existing outgoing edges this is a
    // new writing branch; otherwise it extends the current path.
    let node = new HistNode()
    node.depth = current.depth + 1
    let edge = new HistEdge(current, node, tree.nextId, tr.steps.slice(), revSteps, startBookmark, endBookmark)
    node.parentEdge = edge
    current.edges.push(edge)
    // The newest edit is the most recently used branch.
    current.preferred = edge
    tree.nextId++
    target = node
  }

  let result = new HistoryState(done, Branch.empty, prevRanges, tr.time,
                                composition == null ? history.prevComposition : composition,
                                tree, target)
  pruneDepth(tree, target, (historyKey.get(state)!.spec as any).config as Required<HistoryOptions>)
  return result
}

// Build the transaction that undoes `edge` (moving from `edge.to`
// back to `edge.from`). The edge carries its own inverted steps in the
// current document's coordinates, so undo is self-contained and works
// even at a branch point where the linear redo stack has been emptied.
// The tree only changes position (current node and the default
// branch); no edge coordinates move, because every edge already lives
// in its source node's frame.
function branchUndoTransaction(history: HistoryState, state: EditorState, edge: HistEdge,
                               histOptions: Required<HistoryOptions>, preserveItems: boolean): Transaction {
  let transform = state.tr
  for (let i = edge.revSteps.length - 1; i >= 0; i--)
    transform.maybeStep(edge.revSteps[i])

  let {tree, edgeMap} = cloneTree(history.tree!, null)
  let newEdge = edgeMap.get(edge)!

  // Keep the linear stacks consistent when they still cover the event.
  let pop = history.done.popEvent(state, preserveItems)
  let done = pop ? pop.remaining : history.done
  let undone = history.undone.addTransform(transform, state.selection.getBookmark(), histOptions, preserveItems)
  let newHist = new HistoryState(done, undone, null, 0, -1, tree, newEdge.from)
  // This edge is now the most recently used alternative at its source.
  newEdge.from.preferred = newEdge
  return transform.setSelection(newEdge.startSel.resolve(transform.doc))
    .setMeta(historyKey, {redo: false, historyState: newHist})
}

// Build the transaction that redoes `edge` (moving from `edge.from`
// to `edge.to`). The edge's forward steps are recorded in the source
// node's coordinates — which are the live document's coordinates, since
// the current node is `edge.from` — so they are stepped directly. No
// other edge coordinates change.
function branchRedoTransaction(history: HistoryState, state: EditorState, edge: HistEdge,
                               histOptions: Required<HistoryOptions>, preserveItems: boolean): Transaction {
  let transform = state.tr
  for (let step of edge.steps) transform.maybeStep(step)

  let {tree, edgeMap} = cloneTree(history.tree!, null)
  let newEdge = edgeMap.get(edge)!

  let done = history.done.addTransform(transform, newEdge.startSel, histOptions, preserveItems)
  let newHist = new HistoryState(done, history.undone, null, 0, -1, tree, newEdge.to)
  newEdge.from.preferred = newEdge
  return transform.setSelection(newEdge.endSel.resolve(transform.doc))
    .setMeta(historyKey, {redo: true, historyState: newHist})
}

// Enforce the per-root-to-leaf event limit. The active path is cut at
// the root with the existing overflow tolerance; side branches that
// can no longer be reached from any surviving node are released with
// it. Surviving edge ids are never renumbered.
function pruneDepth(tree: HistTree, current: HistNode, options: Required<HistoryOptions>) {
  let overflow = current.depth - options.depth
  if (overflow <= DEPTH_OVERFLOW) return

  // Nodes on the active path, root to leaf.
  let path: HistNode[] = []
  for (let node: HistNode | null = current; node; node = node.parentEdge ? node.parentEdge.from : null)
    path.push(node)
  path.reverse()

  let newRoot = path[overflow]
  newRoot.parentEdge = null
  tree.root = newRoot
  reDepth(newRoot)

  // Every surviving root-to-leaf path may span at most `depth` events.
  let trim = (node: HistNode) => {
    if (node.depth >= options.depth) {
      node.edges = []
      node.preferred = null
      return
    }
    for (let edge of node.edges) trim(edge.to)
  }
  trim(newRoot)
}

function reDepth(root: HistNode) {
  let visit = (node: HistNode) => {
    for (let edge of node.edges) {
      edge.to.depth = node.depth + 1
      visit(edge.to)
    }
  }
  root.depth = 0
  visit(root)
}

let cachedPreserveItems = false, cachedPreserveItemsPlugins: readonly Plugin[] | null = null
// Check whether any plugin in the given state has a
// `historyPreserveItems` property in its spec, in which case we must
// preserve steps exactly as they came in, so that they can be
// rebased.
function mustPreserveItems(state: EditorState) {
  let plugins = state.plugins
  if (cachedPreserveItemsPlugins != plugins) {
    cachedPreserveItems = false
    cachedPreserveItemsPlugins = plugins
    for (let i = 0; i < plugins.length; i++) if ((plugins[i].spec as any).historyPreserveItems) {
      cachedPreserveItems = true
      break
    }
  }
  return cachedPreserveItems
}

/// Set a flag on the given transaction that will prevent further steps
/// from being appended to an existing history event (so that they
/// require a separate undo command to undo).
export function closeHistory(tr: Transaction) {
  return tr.setMeta(closeHistoryKey, true)
}

const historyKey = new PluginKey("history")
const closeHistoryKey = new PluginKey("closeHistory")

interface HistoryOptions {
  /// The amount of history events that are collected before the
  /// oldest events are discarded. Defaults to 100.
  depth?: number

  /// The delay between changes after which a new group should be
  /// started. Defaults to 500 (milliseconds). Note that when changes
  /// aren't adjacent, a new group is always started.
  newGroupDelay?: number

  /// When true, undoing events and then editing in another direction
  /// does not discard the old redo path. Instead all writing paths are
  /// kept as a tree of history events: ordinary undo walks back along
  /// the current path, redo follows the most recently used branch, and
  /// the alternatives at the current position can be inspected with
  /// [`redoBranches`](#history.redoBranches) and selected with
  /// [`redoBranch`](#history.redoBranch). Defaults to false, which
  /// keeps the classic linear undo/redo behavior.
  branching?: boolean
}

/// Returns a plugin that enables the undo history for an editor. The
/// plugin will track undo and redo stacks, which can be used with the
/// [`undo`](#history.undo) and [`redo`](#history.redo) commands.
///
/// You can set an `"addToHistory"` [metadata
/// property](#state.Transaction.setMeta) of `false` on a transaction
/// to prevent it from being rolled back by undo.
///
/// Pass `branching: true` to keep writing branches: after undoing,
/// new edits create a new branch instead of clearing the redo
/// history.
export function history(config: HistoryOptions = {}): Plugin {
  config = {depth: config.depth || 100,
            newGroupDelay: config.newGroupDelay || 500,
            branching: config.branching || false}

  return new Plugin({
    key: historyKey,

    state: {
      init() {
        if ((config as Required<HistoryOptions>).branching) {
          let root = new HistNode()
          return new HistoryState(Branch.empty, Branch.empty, null, 0, -1, new HistTree(root, 1), root)
        }
        return new HistoryState(Branch.empty, Branch.empty, null, 0, -1)
      },
      apply(tr, hist, state) {
        return applyTransaction(hist, state, tr, config as Required<HistoryOptions>)
      }
    },

    config,

    props: {
      handleDOMEvents: {
        beforeinput(view, e: Event) {
          let inputType = (e as InputEvent).inputType
          let command = inputType == "historyUndo" ? undo : inputType == "historyRedo" ? redo : null
          if (!command || !view.editable) return false
          e.preventDefault()
          return command(view.state, view.dispatch)
        }
      }
    }
  })
}

function buildCommand(redo: boolean, scroll: boolean): Command {
  return (state, dispatch) => {
    let hist = historyKey.getState(state)
    if (!hist) return false
    if (hist.tree) {
      let available = redo ? hist.current!.preferred != null : hist.current!.parentEdge != null
      if (!available) return false
    } else if ((redo ? hist.undone : hist.done).eventCount == 0) {
      return false
    }
    if (dispatch) {
      let tr = histTransaction(hist, state, redo)
      if (tr) dispatch(scroll ? tr.scrollIntoView() : tr)
    }
    return true
  }
}

/// A command function that undoes the last change, if any. In a
/// branching history this walks back along the current writing path.
export const undo = buildCommand(false, true)

/// A command function that redoes the last undone change, if any. In
/// a branching history this follows the most recently used branch at
/// the current position; use [`redoBranch`](#history.redoBranch) to
/// pick a specific alternative.
export const redo = buildCommand(true, true)

/// A command function that undoes the last change. Don't scroll the
/// selection into view.
export const undoNoScroll = buildCommand(false, false)

/// A command function that redoes the last undone change. Don't
/// scroll the selection into view.
export const redoNoScroll = buildCommand(true, false)

/// The amount of undoable events available in a given state. In a
/// branching history this is the number of events from the current
/// node back to the root.
export function undoDepth(state: EditorState) {
  let hist = historyKey.getState(state)
  if (!hist) return 0
  return hist.tree ? hist.current!.depth : hist.done.eventCount
}

/// The amount of redoable events available in a given editor state.
/// In a branching history this is the number of events that can be
/// continuously redone along the current default path.
export function redoDepth(state: EditorState) {
  let hist = historyKey.getState(state)
  if (!hist) return 0
  if (hist.tree) {
    let depth = 0
    for (let node = hist.current!; node.preferred; node = node.preferred.to) depth++
    return depth
  }
  return hist.undone.eventCount
}

/// Describes a redoable alternative at the current history position.
/// Each item corresponds to one outgoing edge of the current node.
export interface RedoBranch {
  /// Stable identifier of this branch for the lifetime of its
  /// underlying edge. The id survives round trips through undo/redo,
  /// branch queries, and transactions that don't change the document,
  /// and is never reused or renumbered while the edge survives.
  id: number

  /// Number of events that can be redone in one continuous sequence
  /// when taking this branch — one for the alternative itself, plus
  /// the events along the default branch at every subsequent node.
  depth: number
}

/// Return the directly redoable branches at the current position of a
/// branching history. Returns an empty array when the history plugin
/// is absent, branching is disabled, or there is nothing to redo.
export function redoBranches(state: EditorState): RedoBranch[] {
  let hist = historyKey.getState(state)
  if (!hist || !hist.tree) return []
  let result: RedoBranch[] = []
  for (let edge of hist.current!.edges) {
    let depth = 1
    for (let node = edge.to; node.preferred; node = node.preferred.to) depth++
    result.push({id: edge.id, depth})
  }
  return result
}

/// Returns a command that redoes one event along the branch identified
/// by `id`. The branch must be a direct alternative of the current
/// history node. The command returns false (and dispatches nothing)
/// when no such branch exists. Without a `dispatch` argument it only
/// queries: it neither changes the default branch nor any other
/// history state.
export function redoBranch(id: number): Command {
  return (state, dispatch) => {
    let hist = historyKey.getState(state)
    if (!hist || !hist.tree) return false
    let edge = hist.current!.edges.find(e => e.id === id)
    if (!edge) return false
    if (dispatch) {
      let histOptions = (historyKey.get(state)!.spec as any).config as Required<HistoryOptions>
      let tr = branchRedoTransaction(hist, state, edge, histOptions, mustPreserveItems(state))
      dispatch(tr.scrollIntoView())
    }
    return true
  }
}

/// Returns true if the given transaction was generated by the history
/// plugin.
export function isHistoryTransaction(tr: Transaction) {
  return tr.getMeta(historyKey) != null
}
