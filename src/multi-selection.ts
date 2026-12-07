import {Mark, Node, ResolvedPos, Slice} from "prosemirror-model"
import {Mappable} from "prosemirror-transform"

import {Selection, SelectionBookmark, SelectionRange, TextSelection} from "./selection"
import type {Transaction} from "./transaction"

/// The pending mark set for a single cursor in a
/// [`MultiTextSelection`](#multi-selection.MultiTextSelection).
///
/// - A `Mark` array holds the explicit format that the next input at
///   that cursor should use. An empty array means that the cursor
///   explicitly uses no marks.
/// - `null` means that the format is inherited from the marks active
///   at the cursor's document position.
export type CursorMarkSlot = readonly Mark[] | null

/// The per-cursor mark sets of a multi-cursor selection, aligned with
/// the selection's ascending [`positions`](#multi-selection.MultiTextSelection.positions).
export type CursorMarks = readonly CursorMarkSlot[]

/// Validate and copy a `cursorMarks` value coming from an API caller
/// or a JSON-ish boundary. Throws a `RangeError` when the shape or the
/// number of slots does not match the current multi-cursor count.
export function normalizeCursorMarks(values: unknown, count: number): CursorMarks {
  if (!Array.isArray(values) || values.length !== count)
    throw new RangeError(`cursorMarks must be an array of exactly ${count} entries`)
  return values.map((slot): CursorMarkSlot => {
    if (slot === null) return null
    if (!Array.isArray(slot) || slot.some((mark) => !(mark instanceof Mark)))
      throw new RangeError("Each cursorMarks entry must be a Mark array or null")
    return (slot as readonly Mark[]).slice()
  })
}

/// A slice may be broadcast to every cursor only when it is closed
/// (no open nodes at either edge) and consists solely of inline
/// content. Open or block-level slices are rejected before any step
/// is produced.
export function assertClosedInlineSlice(slice: Slice): void {
  if (slice.openStart > 0 || slice.openEnd > 0)
    throw new RangeError("MultiTextSelection can only replace with a closed inline slice")
  let hasBlock = false
  slice.content.forEach((node) => {
    if (!node.isInline) hasBlock = true
  })
  if (hasBlock)
    throw new RangeError("MultiTextSelection can only replace with an inline slice")
}

/// Find a valid collapsed text position near `pos` in `doc`, searching
/// forward first and then backward. Returns null when the document
/// contains no textblock at all.
function textLanding(doc: Node, pos: number): number | null {
  let $pos = doc.resolve(pos)
  if ($pos.parent.inlineContent) return $pos.pos
  let found = Selection.findFrom($pos, 1, true) || Selection.findFrom($pos, -1, true)
  return found instanceof TextSelection ? found.head : null
}

export interface ResolvedMultiSelection {
  /// The normalized selection: a `MultiTextSelection` when at least the
  /// primary cursor found a text landing, or an ordinary selection
  /// near the mapped primary position otherwise.
  selection: Selection
  /// Mark slots aligned with the returned multi selection, or null
  /// when the result fell back to an ordinary selection.
  cursorMarks: CursorMarks | null
}

interface Survivor {
  pos: number
  origin: number
}

/// Normalize already-mapped raw cursor positions: move any cursor that
/// landed outside inline content to a nearby text position, merge
/// coincident cursors, and pick the surviving slot of each merge group
/// using the primary-aware rule. When `oldMarks` is given, its slots
/// are carried along by the surviving origins.
export function resolveMultiPositions(
  doc: Node,
  rawPositions: readonly number[],
  primaryOrigin: number,
  oldMarks: CursorMarks | null = null
): ResolvedMultiSelection {
  let count = rawPositions.length
  let landings: (number | null)[] = new Array(count)
  for (let i = 0; i < count; i++) landings[i] = textLanding(doc, rawPositions[i])

  // Without a text landing for the primary cursor there is no
  // multi-cursor selection left — fall back to an ordinary selection
  // near the mapped primary position.
  if (landings[primaryOrigin] === null)
    return {selection: Selection.near(doc.resolve(rawPositions[primaryOrigin])), cursorMarks: null}

  let groups = new Map<number, number[]>()
  for (let i = 0; i < count; i++) {
    let pos = landings[i] as number
    let group = groups.get(pos)
    if (!group) {
      group = []
      groups.set(pos, group)
    }
    group.push(i)
  }

  let survivors: Survivor[] = []
  groups.forEach((origins, pos) => {
    // A merge group containing the original primary cursor keeps that
    // slot alive; otherwise the slot with the smallest ascending
    // index survives.
    let origin = origins.indexOf(primaryOrigin) !== -1 ? primaryOrigin : Math.min(...origins)
    survivors.push({pos, origin})
  })
  survivors.sort((a, b) => a.pos - b.pos || a.origin - b.origin)

  let positions = survivors.map((s) => s.pos)
  let primary = survivors.findIndex((s) => s.origin === primaryOrigin)
  let selection = MultiTextSelection.create(doc, positions, primary)

  let cursorMarks: CursorMarks | null = null
  if (oldMarks)
    cursorMarks = survivors.map((s) => (oldMarks[s.origin] === undefined ? null : oldMarks[s.origin]))

  return {selection, cursorMarks}
}

/// Map a multi-cursor selection through a mapping, mapping every
/// cursor with association direction +1 and applying the merge and
/// mark-follow-survivor rules.
export function mapMultiThrough(
  sel: MultiTextSelection,
  doc: Node,
  mapping: Mappable,
  oldMarks: CursorMarks | null
): ResolvedMultiSelection {
  let raw = sel.positions.map((pos) => mapping.map(pos, 1))
  return resolveMultiPositions(doc, raw, sel.primary, oldMarks)
}

/// A multi-cursor selection holds several collapsed [text
/// selections](#state.TextSelection) at once. Its `positions` are
/// always stored in ascending order, its `ranges` are empty ranges
/// aligned with those positions, and `primary` is the index of the
/// primary cursor in the sorted array (the cursor that `anchor` and
/// `head` point at).
///
/// Each cursor can carry its own pending marks through the
/// [`EditorState.cursorMarks`](#state.EditorState.cursorMarks) /
/// [`Transaction.cursorMarks`](#state.Transaction.cursorMarks) arrays,
/// which are aligned with `positions`.
export class MultiTextSelection extends Selection {
  /// The cursor positions, sorted ascending and guaranteed to be
  /// distinct integer positions inside inline content.
  readonly positions: readonly number[]

  /// The index of the primary cursor in the sorted [`positions`](#positions)
  /// array. `anchor` and `head` point at this cursor.
  readonly primary: number

  /// @internal
  constructor(
    $primary: ResolvedPos,
    ranges: readonly SelectionRange[],
    positions: readonly number[],
    primary: number
  ) {
    super($primary, $primary, ranges)
    this.positions = positions
    this.primary = primary
  }

  /// The primary cursor as a resolved position. Every range of a
  /// multi-cursor selection is empty, so this is always the primary
  /// resolved position (mirroring [`TextSelection.$cursor`](#state.TextSelection.$cursor)).
  get $cursor(): ResolvedPos {
    return this.$head
  }

  /// Create a multi-cursor selection.
  ///
  /// `positions` must be a non-empty array of mutually distinct integer
  /// positions, each pointing into a node with inline content.
  /// `primary` is an index into the *passed* array identifying the
  /// primary cursor (defaults to `0`). The returned instance exposes
  /// positions sorted ascending and the primary as a reordered index.
  /// Throws a `RangeError` for any invalid position or primary index.
  static create(doc: Node, positions: readonly number[], primary: number = 0): MultiTextSelection {
    if (!Array.isArray(positions) || positions.length === 0)
      throw new RangeError("MultiTextSelection.create requires at least one position")
    if (typeof primary !== "number" || !Number.isInteger(primary) || primary < 0 || primary >= positions.length)
      throw new RangeError("MultiTextSelection.create primary must be a valid index into positions")

    for (let i = 0; i < positions.length; i++) {
      let pos = positions[i]
      if (typeof pos !== "number" || !Number.isInteger(pos))
        throw new RangeError(`MultiTextSelection position ${String(pos)} is not an integer`)
      if (pos < 0 || pos > doc.content.size)
        throw new RangeError(`MultiTextSelection position ${pos} is outside the document`)
      if (!doc.resolve(pos).parent.inlineContent)
        throw new RangeError(`MultiTextSelection position ${pos} is not inside inline content`)
    }

    let seen = new Set<number>()
    for (let pos of positions) {
      if (seen.has(pos)) throw new RangeError("MultiTextSelection positions must be mutually distinct")
      seen.add(pos)
    }

    let order = positions.map((pos, index) => ({pos, index})).sort((a, b) => a.pos - b.pos)
    let sortedPositions = order.map((entry) => entry.pos)
    let reorderedPrimary = order.findIndex((entry) => entry.index === primary)

    let ranges = sortedPositions.map((pos) => new SelectionRange(doc.resolve(pos), doc.resolve(pos)))
    return new MultiTextSelection(
      doc.resolve(sortedPositions[reorderedPrimary]),
      ranges,
      sortedPositions,
      reorderedPrimary
    )
  }

  /// Two multi selections are equal when they have the same sorted
  /// positions and the same primary index.
  eq(other: Selection): boolean {
    return other instanceof MultiTextSelection &&
      other.primary === this.primary &&
      other.positions.length === this.positions.length &&
      this.positions.every((pos, i) => pos === other.positions[i])
  }

  /// Map all cursors through `mapping` with association direction
  /// `+1`, finding text landings and merging coincident cursors.
  map(doc: Node, mapping: Mappable): Selection {
    return mapMultiThrough(this, doc, mapping, null).selection
  }

  /// Serialize to the `multiText` selection JSON format:
  /// `{type: "multiText", positions, primary}`.
  toJSON(): any {
    return {type: "multiText", positions: this.positions.slice(), primary: this.primary}
  }

  /// Deserialize a `multiText` selection JSON object.
  static fromJSON(doc: Node, json: any): MultiTextSelection {
    if (!json || !Array.isArray(json.positions))
      throw new RangeError("Invalid input for MultiTextSelection.fromJSON")
    let primary = typeof json.primary === "number" ? json.primary : 0
    return MultiTextSelection.create(doc, json.positions, primary)
  }

  /// Return a mappable bookmark that preserves the sorted slot order
  /// and the primary identity.
  getBookmark(): SelectionBookmark {
    return new MultiTextBookmark(this.positions.slice(), this.primary)
  }

  /// Broadcast a (closed inline) slice replacement to every cursor.
  /// The transaction performs the validation and the multi-cursor
  /// insertion.
  replace(tr: Transaction, content: Slice = Slice.empty): void {
    tr.replaceMultiSlice(this, content)
  }
}

Selection.jsonID("multiText", MultiTextSelection)

class MultiTextBookmark implements SelectionBookmark {
  constructor(
    private readonly positions: readonly number[],
    private readonly primary: number
  ) {}

  map(mapping: Mappable): SelectionBookmark {
    return new MultiTextBookmark(this.positions.map((pos) => mapping.map(pos, 1)), this.primary)
  }

  resolve(doc: Node): Selection {
    return resolveMultiPositions(doc, this.positions, this.primary).selection
  }
}
