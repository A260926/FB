import {Transform, Step} from "prosemirror-transform"
import {Mark, MarkType, Node, Slice} from "prosemirror-model"
import {type EditorView} from "prosemirror-view"
import {Selection} from "./selection"
import {
  MultiTextSelection,
  normalizeCursorMarks,
  assertClosedInlineSlice,
  mapMultiThrough,
  resolveMultiPositions,
  type CursorMarks
} from "./multi-selection"
import {Plugin, PluginKey} from "./plugin"
import {EditorState} from "./state"

/// Commands are functions that take a state and a an optional
/// transaction dispatch function and...
///
///  - determine whether they apply to this state
///  - if not, return false
///  - if `dispatch` was passed, perform their effect, possibly by
///    passing a transaction to `dispatch`
///  - return true
///
/// In some cases, the editor view is passed as a third argument.
export type Command = (state: EditorState, dispatch?: (tr: Transaction) => void, view?: EditorView) => boolean

const UPDATED_SEL = 1, UPDATED_MARKS = 2, UPDATED_SCROLL = 4

/// An editor state transaction, which can be applied to a state to
/// create an updated state. Use
/// [`EditorState.tr`](#state.EditorState.tr) to create an instance.
///
/// Transactions track changes to the document (they are a subclass of
/// [`Transform`](#transform.Transform)), but also other state changes,
/// like selection updates and adjustments of the set of [stored
/// marks](#state.EditorState.storedMarks). In addition, you can store
/// metadata properties in a transaction, which are extra pieces of
/// information that client code or plugins can use to describe what a
/// transaction represents, so that they can update their [own
/// state](#state.StateField) accordingly.
///
/// The [editor view](#view.EditorView) uses a few metadata
/// properties: it will attach a property `"pointer"` with the value
/// `true` to selection transactions directly caused by mouse or touch
/// input, a `"composition"` property holding an ID identifying the
/// composition that caused it to transactions caused by composed DOM
/// input, and a `"uiEvent"` property of that may be `"paste"`,
/// `"cut"`, or `"drop"`.
export class Transaction extends Transform {
  /// The timestamp associated with this transaction, in the same
  /// format as `Date.now()`.
  time: number

  private curSelection: Selection
  // The step count for which the current selection is valid.
  private curSelectionFor = 0
  // Bitfield to track which aspects of the state were updated by
  // this transaction.
  private updated = 0
  // Object used to store metadata properties for the transaction.
  private meta: {[name: string]: any} = Object.create(null)

  /// The stored marks set by this transaction, if any. Under a
  /// [`MultiTextSelection`](#multi-selection.MultiTextSelection) this
  /// is a projection of the primary cursor's slot in
  /// [`cursorMarks`](#cursorMarks).
  storedMarks: readonly Mark[] | null

  /// The per-cursor pending mark sets, aligned with the sorted
  /// positions of the current `MultiTextSelection`. Null for ordinary
  /// selections. Each entry is a `Mark` array (an empty array means
  /// explicit no-formatting) or `null` (inherit the marks at that
  /// cursor's document position).
  cursorMarks: CursorMarks | null

  /// @internal
  constructor(state: EditorState) {
    super(state.doc)
    this.time = Date.now()
    this.curSelection = state.selection
    this.storedMarks = state.storedMarks
    this.cursorMarks = state.cursorMarks
      ? state.cursorMarks.map((slot) => (slot === null ? null : slot.slice()))
      : state.selection instanceof MultiTextSelection
        ? state.selection.positions.map(() => null)
        : null
  }

  /// The transaction's current selection. This defaults to the editor
  /// selection [mapped](#state.Selection.map) through the steps in the
  /// transaction, but can be overwritten with
  /// [`setSelection`](#state.Transaction.setSelection).
  get selection(): Selection {
    if (this.curSelectionFor < this.steps.length) {
      let mapping = this.mapping.slice(this.curSelectionFor)
      if (this.curSelection instanceof MultiTextSelection) {
        let mapped = mapMultiThrough(this.curSelection, this.doc, mapping, this.cursorMarks)
        let mappedSelection = mapped.selection
        this.curSelection = mappedSelection
        this.cursorMarks = mapped.cursorMarks
        this.storedMarks = mappedSelection instanceof MultiTextSelection
          ? (this.cursorMarks?.[mappedSelection.primary] ?? null)
          : null
      } else {
        this.curSelection = this.curSelection.map(this.doc, mapping)
      }
      this.curSelectionFor = this.steps.length
    }
    return this.curSelection
  }

  /// Update the transaction's current selection. Will determine the
  /// selection that the editor gets when the transaction is applied.
  setSelection(selection: Selection): this {
    if (selection.$from.doc != this.doc)
      throw new RangeError("Selection passed to setSelection must point at the current document")
    this.curSelection = selection
    this.curSelectionFor = this.steps.length
    this.updated = (this.updated | UPDATED_SEL) & ~UPDATED_MARKS
    // Explicitly choosing a selection discards all pending input
    // formats. A multi selection starts with every slot inheriting
    // its document marks.
    this.storedMarks = null
    this.cursorMarks = selection instanceof MultiTextSelection
      ? selection.positions.map(() => null)
      : null
    return this
  }

  /// Whether the selection was explicitly updated by this transaction.
  get selectionSet() {
    return (this.updated & UPDATED_SEL) > 0
  }

  /// Set the current stored marks. Under a multi-cursor selection the
  /// same format is assigned to every cursor slot.
  setStoredMarks(marks: readonly Mark[] | null): this {
    let selection = this.selection
    if (selection instanceof MultiTextSelection)
      return this.setCursorMarks(selection.positions.map(() => marks))
    this.storedMarks = marks
    this.updated |= UPDATED_MARKS
    return this
  }

  /// Set the per-cursor pending mark sets. `values` must be an array
  /// with exactly as many entries as the current (possibly mapped and
  /// merged) multi-cursor selection has positions. Each entry is a
  /// `Mark` array (an empty array explicitly disables marks for that
  /// cursor) or `null` to inherit the marks at that cursor. Throws a
  /// `RangeError` and leaves the transaction unchanged when the array
  /// is invalid or the count does not match.
  setCursorMarks(values: CursorMarks): this {
    let selection = this.selection
    if (!(selection instanceof MultiTextSelection))
      throw new RangeError("setCursorMarks requires a MultiTextSelection")
    // Validate and copy before touching any transaction state, so a
    // rejected call leaves the transaction as it was.
    let normalized = normalizeCursorMarks(values, selection.positions.length)
    this.cursorMarks = normalized
    this.storedMarks = normalized[selection.primary] ?? null
    this.updated |= UPDATED_MARKS
    return this
  }

  /// Make sure the current stored marks or, if that is null, the marks
  /// at the selection, match the given set of marks. Does nothing if
  /// this is already the case. Under a multi-cursor selection the
  /// given format is applied to every cursor slot.
  ensureMarks(marks: readonly Mark[]): this {
    let selection = this.selection
    if (selection instanceof MultiTextSelection)
      return this.setStoredMarks(marks)
    if (!Mark.sameSet(this.storedMarks || selection.$from.marks(), marks))
      this.setStoredMarks(marks)
    return this
  }

  /// Add a mark to the set of stored marks. Under a multi-cursor
  /// selection the mark is added to each cursor's own explicit mark
  /// set, or to the marks inherited at its position when its slot is
  /// `null`; the other slots' formats are left untouched.
  addStoredMark(mark: Mark): this {
    let selection = this.selection
    if (selection instanceof MultiTextSelection) {
      let values = selection.positions.map((_pos, i) => {
        let slot = this.cursorMarks ? this.cursorMarks[i] : null
        let base = slot !== null && slot !== undefined ? slot : selection.ranges[i].$from.marks()
        return mark.addToSet(base)
      })
      return this.setCursorMarks(values)
    }
    return this.ensureMarks(mark.addToSet(this.storedMarks || selection.$head.marks()))
  }

  /// Remove a mark or mark type from the set of stored marks. Under a
  /// multi-cursor selection the mark is removed from each cursor's own
  /// explicit or inherited mark set, without affecting the other
  /// slots.
  removeStoredMark(mark: Mark | MarkType): this {
    let selection = this.selection
    if (selection instanceof MultiTextSelection) {
      let values = selection.positions.map((_pos, i) => {
        let slot = this.cursorMarks ? this.cursorMarks[i] : null
        let base = slot !== null && slot !== undefined ? slot : selection.ranges[i].$from.marks()
        return mark.removeFromSet(base)
      })
      return this.setCursorMarks(values)
    }
    return this.ensureMarks(mark.removeFromSet(this.storedMarks || selection.$head.marks()))
  }

  /// Whether the stored marks were explicitly set for this transaction.
  get storedMarksSet() {
    return (this.updated & UPDATED_MARKS) > 0
  }

  /// @internal
  addStep(step: Step, doc: Node) {
    super.addStep(step, doc)
    this.updated = this.updated & ~UPDATED_MARKS
    this.storedMarks = null
  }

  /// Update the timestamp for the transaction.
  setTime(time: number): this {
    this.time = time
    return this
  }

  /// Replace the current selection with the given slice.
  replaceSelection(slice: Slice): this {
    this.selection.replace(this, slice)
    return this
  }

  /// Replace the selection with the given node. When `inheritMarks` is
  /// true and the content is inline, it inherits the marks from the
  /// place where it is inserted. Under a
  /// [`MultiTextSelection`](#multi-selection.MultiTextSelection) the
  /// node is inserted at every cursor, using each cursor's own mark
  /// slot when `inheritMarks` is true. Block-level nodes are rejected
  /// before any step is produced.
  replaceSelectionWith(node: Node, inheritMarks = true): this {
    let selection = this.selection
    if (selection instanceof MultiTextSelection) {
      let nodes = selection.positions.map((_pos, i) => {
        if (!inheritMarks) return node
        let slot = this.cursorMarks ? this.cursorMarks[i] : null
        let marks = slot !== null && slot !== undefined ? slot : selection.ranges[i].$from.marks()
        return node.mark(marks)
      })
      return this.replaceMultiNodes(selection, nodes)
    }
    if (inheritMarks)
      node = node.mark(this.storedMarks || (selection.empty ? selection.$from.marks() : (selection.$from.marksAcross(selection.$to) || Mark.none)))
    selection.replaceWith(this, node)
    return this
  }

  /// Insert the same closed inline slice at every cursor of a
  /// multi-cursor selection. Open or block-level slices are rejected
  /// before any step is produced.
  /// @internal
  replaceMultiSlice(sel: MultiTextSelection, slice: Slice): this {
    assertClosedInlineSlice(slice)
    this.broadcastMulti(sel, (_i, pos) => { this.replaceRange(pos, pos, slice) })
    return this
  }

  /// Insert one (already mark-prepared) inline node per cursor of a
  /// multi-cursor selection. All nodes must be inline; validation
  /// happens before any step is added.
  /// @internal
  replaceMultiNodes(sel: MultiTextSelection, nodes: readonly Node[]): this {
    if (nodes.length !== sel.positions.length)
      throw new RangeError("MultiTextSelection broadcast expects one node per cursor")
    for (let node of nodes)
      if (!node.isInline)
        throw new RangeError("MultiTextSelection can only insert inline nodes")
    this.broadcastMulti(sel, (i, pos) => { this.replaceRangeWith(pos, pos, nodes[i]) })
    return this
  }

  /// Perform a broadcast insertion at every cursor. Insertions run from
  /// the last (highest) position to the first so earlier coordinates
  /// stay valid, then the new cursor ends and the mark slots are
  /// resolved through the same survivor mapping used for ordinary
  /// document changes.
  private broadcastMulti(
    sel: MultiTextSelection,
    insertAt: (index: number, pos: number) => void
  ): void {
    let positions = sel.positions.slice()
    for (let i = positions.length - 1; i >= 0; i--) insertAt(i, positions[i])

    let ends = positions.map((pos) => this.mapping.map(pos, 1))
    let finalized = resolveMultiPositions(this.doc, ends, sel.primary, this.cursorMarks)
    this.curSelection = finalized.selection
    this.cursorMarks = finalized.cursorMarks
    this.curSelectionFor = this.steps.length
    this.updated |= UPDATED_SEL
    this.storedMarks = finalized.selection instanceof MultiTextSelection
      ? (this.cursorMarks?.[finalized.selection.primary] ?? null)
      : null
  }

  /// Delete the selection.
  deleteSelection(): this {
    this.selection.replace(this)
    return this
  }

  /// Replace the given range, or the selection if no range is given,
  /// with a text node containing the given string. Without explicit
  /// coordinates and with a multi-cursor selection, the text is
  /// inserted at every cursor, each using its own explicit or
  /// inherited marks.
  insertText(text: string, from?: number, to?: number): this {
    let schema = this.doc.type.schema
    if (from == null) {
      let selection = this.selection
      if (selection instanceof MultiTextSelection) {
        if (!text) return this.deleteSelection()
        let nodes = selection.positions.map((_pos, i) => {
          let slot = this.cursorMarks ? this.cursorMarks[i] : null
          let marks = slot !== null && slot !== undefined ? slot : selection.ranges[i].$from.marks()
          return schema.text(text, marks)
        })
        return this.replaceMultiNodes(selection, nodes)
      }
      if (!text) return this.deleteSelection()
      return this.replaceSelectionWith(schema.text(text), true)
    } else {
      if (to == null) to = from
      if (!text) return this.deleteRange(from, to)
      let marks = this.storedMarks
      if (!marks) {
        let $from = this.doc.resolve(from)
        marks = to == from ? $from.marks() : $from.marksAcross(this.doc.resolve(to))
      }
      this.replaceRangeWith(from, to, schema.text(text, marks))
      if (!this.selection.empty && this.selection.to == from + text.length)
        this.setSelection(Selection.near(this.selection.$to))
      return this
    }
  }

  /// Store a metadata property in this transaction, keyed either by
  /// name or by plugin.
  setMeta(key: string | Plugin | PluginKey, value: any): this {
    this.meta[typeof key == "string" ? key : key.key] = value
    return this
  }

  /// Retrieve a metadata property for a given name or plugin.
  getMeta(key: string | Plugin | PluginKey) {
    return this.meta[typeof key == "string" ? key : key.key]
  }

  /// Returns true if this transaction doesn't contain any metadata,
  /// and can thus safely be extended.
  get isGeneric() {
    for (let _ in this.meta) return false
    return true
  }

  /// Indicate that the editor should scroll the selection into view
  /// when updated to the state produced by this transaction.
  scrollIntoView(): this {
    this.updated |= UPDATED_SCROLL
    return this
  }

  /// True when this transaction has had `scrollIntoView` called on it.
  get scrolledIntoView() {
    return (this.updated & UPDATED_SCROLL) > 0
  }
}
