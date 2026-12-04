import {Command, EditorState, Plugin, PluginKey, Transaction} from "prosemirror-state"
import {Slice} from "prosemirror-model"
import {AddMarkStep, RemoveMarkStep} from "prosemirror-transform"

import {SearchQuery, SearchResult, checkWordBoundary} from "./query"

/// Reason why a review candidate can no longer be safely replaced.
export type ReviewConflictCode =
  /// The interior of the candidate was rewritten, deleted or formatted
  /// by a transaction after the batch was opened. This is latched
  /// permanently for the batch.
  | "internally-edited"
  /// The position mapped from the original range is no longer a valid
  /// position in the document.
  | "range-invalid"
  /// The frozen query no longer matches at the mapped position
  /// (including regular-expression context).
  | "no-longer-matches"
  /// The query uses whole-word matching and a word boundary was lost.
  | "word-boundary"
  /// The query's filter no longer accepts the result.
  | "filter-rejected"

/// A single conflict attached to a review candidate.
export interface ReviewConflict {
  code: ReviewConflictCode
  /// Human-readable, UI-ready explanation (in the panel's language).
  message: string
}

/// One fixed hit in a review batch. Its `id` is stable for the whole
/// lifetime of the batch; `from`/`to` are the current positions after
/// mapping intervening transactions.
export interface ReviewCandidate {
  /// Stable identity, unique within the batch (and across batches via
  /// the batch id prefix).
  id: string
  /// Ordinal of the hit at batch creation (0-based, in document order).
  index: number
  /// Range of the hit when the batch was opened.
  initialFrom: number
  initialTo: number
  /// Current mapped range in the latest document.
  from: number
  to: number
  /// The matched text captured when the batch was opened, for display.
  matchText: string
  /// Whether the candidate is checked for confirmation. Defaults to
  /// true for every hit present at batch creation.
  checked: boolean
  /// Latched flag: the candidate's interior was touched by an edit at
  /// any point. Never cleared, even if the text is restored.
  latched: boolean
  /// Current conflict reasons (always includes the latched edit reason
  /// once `latched` is true).
  conflicts: ReviewConflict[]
}

/// Configuration for opening a review batch. The search query, replace
/// expression and range are frozen for the lifetime of the batch.
export interface ReviewStartOptions {
  /// Search string (or regular expression when `regexp` is set).
  search: string
  /// Replacement expression, supporting the same `$1`/`$&` placeholders
  /// as the regular replace commands.
  replace?: string
  caseSensitive?: boolean
  /// Disable the `\n`/`\r`/`\t` unescaping of the search string.
  literal?: boolean
  regexp?: boolean
  wholeWord?: boolean
  /// Optional filter, identical to `SearchQuery`'s filter.
  filter?: (state: EditorState, result: SearchResult) => boolean
  /// Fixed search range. Defaults to the whole document.
  range?: {from: number, to: number} | null
}

/// An immutable-ish review batch held by the review plugin state.
export interface ReviewBatch {
  /// Unique identity of this batch. Every panel action must carry it;
  /// actions carrying a previous batch's id are ignored.
  id: string
  /// The frozen query (including its frozen replace expression).
  query: SearchQuery
  /// The frozen search range.
  range: {from: number, to: number}
  /// The candidates fixed at batch creation, with stable ids.
  candidates: ReviewCandidate[]
  /// Bumped whenever the batch state changes (transactions, toggles).
  revision: number
  /// Timestamp of batch creation.
  startedAt: number
}

/// Result of a candidate checkbox / cancel action.
export interface ReviewActionOutcome {
  ok: boolean
  /// True when the action referenced a batch that is not the active
  /// one (a stale panel from an earlier batch). No transaction was
  /// dispatched in that case.
  stale: boolean
  dispatched: boolean
}

/// Result of attempting to confirm a batch.
export interface ReviewConfirmOutcome {
  ok: boolean
  stale: boolean
  /// Whether a confirmation transaction was dispatched.
  dispatched: boolean
  /// Number of checked candidates that were replaced.
  replaced: number
  batchId: string
  /// Checked candidates that currently have conflicts; when non-empty
  /// no document change was made and the batch was not consumed.
  blocked?: ReviewCandidate[]
  /// The single transaction built for a successful confirmation.
  transaction?: Transaction
}

/// Metadata protocol carried by transactions that update the review
/// plugin state.
export type ReviewMeta =
  | {kind: "start", batch: ReviewBatch}
  | {kind: "toggle", batchId: string, candidateId: string, checked: boolean}
  | {kind: "cancel", batchId: string}
  | {kind: "close", batchId: string}

/// Plugin key holding the active review batch (or `null`).
export const reviewKey = new PluginKey<ReviewBatch | null>("review-replace")

/// A minimal subscription bus used by panels mounted against a real
/// `EditorView` (the plugin's plugin-view emits after each dispatch).
export interface ReviewBus {
  subscribe(listener: () => void): () => void
}

interface ReviewBusInternal extends ReviewBus {
  emit(): void
}

function createReviewBus(): ReviewBusInternal {
  let listeners = new Set<() => void>()
  return {
    subscribe(listener) {
      listeners.add(listener)
      return () => { listeners.delete(listener) }
    },
    emit() {
      for (let listener of [...listeners]) listener()
    }
  }
}

/// The review-replace plugin. It keeps the active review batch and
/// tracks candidate identities through ordinary ProseMirror
/// transactions (including collaborative transactions marked with
/// `addToHistory: false`). It does not affect the existing search
/// plugin, its highlights or its commands.
///
/// `onUpdate`, when given, is invoked from the plugin view's update
/// hook after every dispatched transaction with the current batch.
export interface ReviewPlugin extends Plugin<ReviewBatch | null> {
  readonly reviewBus: ReviewBus
}

export function reviewReplace(options: {
  onUpdate?: (batch: ReviewBatch | null, state: EditorState) => void
} = {}): ReviewPlugin {
  let bus = createReviewBus()
  let plugin = new Plugin<ReviewBatch | null>({
    key: reviewKey,
    state: {
      init() {
        return null
      },
      apply(tr, prev, _oldState, state) {
        let meta = tr.getMeta(reviewKey) as ReviewMeta | undefined
        if (meta) {
          if (meta.kind === "start") return meta.batch
          // Every other meta action is bound to a specific batch id.
          // A delayed action from an old panel must never touch the
          // batch that is active now.
          if (!prev || prev.id !== meta.batchId) return prev
          if (meta.kind === "toggle") return toggleCandidate(prev, meta.candidateId, meta.checked)
          // "cancel" and "close" both remove this batch's state.
          return null
        }
        if (prev && tr.docChanged) return advanceBatch(prev, tr, state)
        return prev
      }
    },
    view() {
      return {
        update(view) {
          bus.emit()
          options.onUpdate?.(reviewKey.getState(view.state) ?? null, view.state)
        }
      }
    }
  }) as ReviewPlugin
  ;(plugin as unknown as {reviewBus: ReviewBus}).reviewBus = bus
  return plugin
}

/// Get the update bus attached to a plugin created by
/// [`reviewReplace`]. Panels can subscribe to it to re-render after
/// transactions.
export function getReviewBus(plugin: Plugin): ReviewBus | null {
  return (plugin as Partial<ReviewPlugin>).reviewBus ?? null
}

let batchSeq = 0

function newBatchId() {
  batchSeq++
  return `review-batch-${Date.now().toString(36)}-${batchSeq}-${Math.random().toString(36).slice(2, 8)}`
}

function describeQuery(query: SearchQuery) {
  return query.regexp ? `/${query.search}/` : `“${query.search}”`
}

/// Scan the document (or the fixed range) with the query and build a
/// fresh review batch. This is a pure operation: it does not dispatch
/// anything and does not touch plugin state. Every hit gets a stable
/// id and is checked by default.
///
/// Returns `null` when the query is invalid (empty or bad regexp).
export function createReviewBatch(state: EditorState, options: ReviewStartOptions): ReviewBatch | null {
  let query = new SearchQuery({
    search: options.search,
    caseSensitive: options.caseSensitive,
    literal: options.literal,
    regexp: options.regexp,
    replace: options.replace || "",
    wholeWord: options.wholeWord,
    filter: options.filter
  })
  if (!query.valid) return null

  let docSize = state.doc.content.size
  let range = options.range
    ? {from: options.range.from, to: options.range.to}
    : {from: 0, to: docSize}
  range = {
    from: Math.max(0, Math.min(range.from, docSize)),
    to: Math.max(0, Math.min(range.to, docSize))
  }
  if (range.from > range.to) {
    let tmp = range.from
    range.from = range.to
    range.to = tmp
  }

  let id = newBatchId()
  let candidates: ReviewCandidate[] = []
  let pos = range.from
  for (let index = 0;; index++) {
    let result = query.findNext(state, pos, range.to)
    if (!result) break
    candidates.push({
      id: `${id}#c${index}`,
      index,
      initialFrom: result.from,
      initialTo: result.to,
      from: result.from,
      to: result.to,
      matchText: state.doc.textBetween(result.from, result.to),
      checked: true,
      latched: false,
      conflicts: []
    })
    pos = result.to
  }

  let batch: ReviewBatch = {
    id,
    query,
    range,
    candidates,
    revision: 0,
    startedAt: Date.now()
  }
  batch.candidates = batch.candidates.map(candidate => evaluateCandidate(state, query, candidate))
  return batch
}

/// Get the currently active review batch, or `null` when no review is
/// open (including after cancel/confirm close).
export function getReviewBatch(state: EditorState): ReviewBatch | null {
  return reviewKey.getState(state) ?? null
}

function toggleCandidate(batch: ReviewBatch, candidateId: string, checked: boolean): ReviewBatch {
  return {
    ...batch,
    revision: batch.revision + 1,
    candidates: batch.candidates.map(candidate =>
      candidate.id === candidateId ? {...candidate, checked} : candidate)
  }
}

/// Advance a batch through one transaction: map every candidate and
/// latch permanent conflicts for steps touching candidate interiors.
function advanceBatch(batch: ReviewBatch, tr: Transaction, state: EditorState): ReviewBatch {
  let candidates = batch.candidates.map(candidate => advanceCandidate(candidate, tr))
  candidates = candidates.map(candidate => evaluateCandidate(state, batch.query, candidate))
  return {...batch, candidates, revision: batch.revision + 1}
}

function advanceCandidate(candidate: ReviewCandidate, tr: Transaction): ReviewCandidate {
  let currentFrom = candidate.from
  let currentTo = candidate.to
  let latched = candidate.latched

  for (let step of tr.steps) {
    if (!latched && stepTouchesCandidate(step, currentFrom, currentTo)) latched = true
    let map = step.getMap()
    // Bias the start toward the right and the end toward the left so
    // that text inserted exactly at either endpoint stays outside the
    // candidate's mapped span.
    currentFrom = map.map(currentFrom, 1)
    currentTo = map.map(currentTo, -1)
  }

  // Once an interior edit collapsed the span, the opposing endpoint
  // biases can resolve to an inverted interval around a rebuild point.
  // Such a candidate is latched anyway and can only be submitted
  // unchecked; keep its displayed interval ordered.
  if (currentFrom > currentTo) {
    let swapped = currentFrom
    currentFrom = currentTo
    currentTo = swapped
  }

  return {...candidate, from: currentFrom, to: currentTo, latched}
}

/// Whether a single step modifies content inside the candidate's
/// half-open interval `[from, to)` (coordinates in the document the
/// step is applied to). Endpoint-only insertions and adjacent edits
/// do not count.
function stepTouchesCandidate(step: any, from: number, to: number): boolean {
  if (step instanceof AddMarkStep || step instanceof RemoveMarkStep) {
    // Mark steps carry their range directly and have an identity map.
    return step.from < to && step.to > from
  }
  let ranges: number[] | undefined = step.getMap?.().ranges
  if (!ranges) return false
  for (let i = 0; i + 2 < ranges.length; i += 3) {
    let start = ranges[i]
    let oldSize = ranges[i + 1]
    if (oldSize === 0) {
      // Pure insertion: only an insertion strictly inside the span is
      // an internal edit; insertions at `from` or `to` are endpoints.
      if (from < start && start < to) return true
    } else if (start < to && start + oldSize > from) {
      // A replacement/deletion whose old range overlaps the interior.
      return true
    }
  }
  return false
}

/// Run the frozen query's raw implementation (without whole-word or
/// filter rejection) against the full containing textblock context and
/// require the match to land exactly on the mapped range. Using the
/// full document end keeps trailing regex context (e.g. `\b`) visible.
function findExactMatch(query: SearchQuery, state: EditorState, from: number, to: number): SearchResult | null {
  let result = query.impl.findNext(state, from, state.doc.content.size)
  if (result && result.from === from && result.to === to) return result
  return null
}

/// Re-verify one candidate against the current document. The latched
/// edit conflict is permanent; live checks cover mapping validity,
/// exact query re-matching (regex context included), whole-word
/// boundaries and filters.
function evaluateCandidate(state: EditorState, query: SearchQuery, candidate: ReviewCandidate): ReviewCandidate {
  let conflicts: ReviewConflict[] = []

  if (candidate.latched) {
    conflicts.push({
      code: "internally-edited",
      message: "候选内部内容已被改写、删除或格式化（冲突已永久标记，即使文字恢复也不会重新认领）"
    })
  }

  let {from, to} = candidate
  let docSize = state.doc.content.size
  if (!Number.isInteger(from) || !Number.isInteger(to) || from < 0 || to < from || to > docSize) {
    conflicts.push({
      code: "range-invalid",
      message: "映射后的候选位置已失效，可能文档结构发生了变化"
    })
    return {...candidate, conflicts}
  }

  let raw = findExactMatch(query, state, from, to)
  if (!raw) {
    conflicts.push({
      code: "no-longer-matches",
      message: `原查询 ${describeQuery(query)} 在映射后的位置已不再成立（查询上下文发生变化）`
    })
  } else {
    if (query.wholeWord && !(checkWordBoundary(state, from) && checkWordBoundary(state, to))) {
      conflicts.push({
        code: "word-boundary",
        message: "整词匹配条件已失效：候选旁边新增或修改了字符，边界不再成立"
      })
    }
    if (query.filter && !query.filter(state, raw)) {
      conflicts.push({
        code: "filter-rejected",
        message: "查询过滤器不再接受该候选"
      })
    }
  }

  return {...candidate, conflicts}
}

function reevaluateBatch(state: EditorState, batch: ReviewBatch): ReviewBatch {
  return {
    ...batch,
    candidates: batch.candidates.map(candidate => evaluateCandidate(state, batch.query, candidate))
  }
}

/// Open a review batch as a command. With a dispatch function the
/// start metadata transaction is dispatched (the plugin stores the
/// batch); without one it only reports whether a batch could be
/// created and never mutates state.
export function reviewStartCommand(options: ReviewStartOptions): Command {
  return (state, dispatch) => {
    let batch = createReviewBatch(state, options)
    if (!batch) return false
    if (dispatch) dispatch(state.tr.setMeta(reviewKey, {kind: "start", batch} as ReviewMeta))
    return true
  }
}

/// Toggle one candidate's checked state, bound to a specific batch
/// id. A stale batch id makes the command return false and dispatch
/// nothing.
export function toggleReviewCandidateCommand(batchId: string, candidateId: string, checked: boolean): Command {
  return (state, dispatch) => {
    let batch = reviewKey.getState(state)
    if (!batch || batch.id !== batchId) return false
    if (!batch.candidates.some(candidate => candidate.id === candidateId)) return false
    if (dispatch) {
      dispatch(state.tr.setMeta(reviewKey, {
        kind: "toggle", batchId, candidateId, checked
      } as ReviewMeta))
    }
    return true
  }
}

/// Cancel the batch with the given id. Only removes this batch's
/// state; stale ids are ignored.
export function cancelReviewCommand(batchId: string): Command {
  return (state, dispatch) => {
    let batch = reviewKey.getState(state)
    if (!batch || batch.id !== batchId) return false
    if (dispatch) dispatch(state.tr.setMeta(reviewKey, {kind: "cancel", batchId} as ReviewMeta))
    return true
  }
}

/// Confirm the checked candidates of the batch with the given id as
/// a command. Returns false when the batch is stale or a checked
/// candidate is blocked by a conflict (in which case nothing is
/// dispatched).
export function confirmReviewCommand(batchId: string): Command {
  return (state, dispatch) => {
    let outcome = confirmReviewBatch(state, batchId, dispatch ?? undefined)
    return outcome.ok
  }
}

/// Set a candidate's checked flag through the public action API.
/// Passing no `dispatch` performs a validity check only.
export function setReviewCandidateChecked(
  state: EditorState,
  batchId: string,
  candidateId: string,
  checked: boolean,
  dispatch?: (tr: Transaction) => void
): ReviewActionOutcome {
  let batch = reviewKey.getState(state)
  if (!batch || batch.id !== batchId) return {ok: false, stale: true, dispatched: false}
  if (!batch.candidates.some(candidate => candidate.id === candidateId)) {
    return {ok: false, stale: false, dispatched: false}
  }
  if (dispatch) {
    dispatch(state.tr.setMeta(reviewKey, {
      kind: "toggle", batchId, candidateId, checked
    } as ReviewMeta))
  }
  return {ok: true, stale: false, dispatched: !!dispatch}
}

/// Cancel the active batch if its id matches. Passing no `dispatch`
/// performs a validity check only.
export function cancelReviewBatch(
  state: EditorState,
  batchId: string,
  dispatch?: (tr: Transaction) => void
): ReviewActionOutcome {
  let batch = reviewKey.getState(state)
  if (!batch || batch.id !== batchId) return {ok: false, stale: true, dispatched: false}
  if (dispatch) dispatch(state.tr.setMeta(reviewKey, {kind: "cancel", batchId} as ReviewMeta))
  return {ok: true, stale: false, dispatched: !!dispatch}
}

/// Confirm the checked candidates of `batchId`.
///
/// Before building the replacement, every checked candidate is
/// re-verified against the current document with the frozen query
/// (whole-word and regex context included). If any checked candidate
/// has a conflict, the call returns `ok: false` with the blocking
/// candidates and dispatches nothing — the document is untouched and
/// the batch stays open.
///
/// On success all checked replacements are composed into a SINGLE
/// transaction (so the history plugin records one undo step), reusing
/// [`SearchQuery.getReplacements`] for rich-text capture groups, and
/// the batch is closed via metadata on that same transaction.
///
/// With no `dispatch` function the call is a pure dry run: it returns
/// the validation result but never builds a dispatched transaction or
/// consumes the batch.
export function confirmReviewBatch(
  state: EditorState,
  batchId: string,
  dispatch?: (tr: Transaction) => void
): ReviewConfirmOutcome {
  let batch = reviewKey.getState(state)
  if (!batch || batch.id !== batchId) {
    return {ok: false, stale: true, dispatched: false, replaced: 0, batchId}
  }

  let fresh = reevaluateBatch(state, batch)
  let checked = fresh.candidates.filter(candidate => candidate.checked)
  let blocked = checked.filter(candidate => candidate.conflicts.length > 0)
  if (blocked.length > 0) {
    return {
      ok: false, stale: false, dispatched: false, replaced: 0,
      batchId, blocked
    }
  }

  let tr = state.tr
  let ranges: {from: number, to: number, insert: Slice}[] = []
  let replaced = 0

  for (let candidate of checked) {
    let result = findExactMatch(batch.query, state, candidate.from, candidate.to)
    // `blocked` above already guarantees the exact match (and boundaries).
    if (!result) continue
    let replacements = batch.query.getReplacements(state, result)
    for (let part of replacements) ranges.push(part)
    replaced++
  }

  // Apply back-to-front so earlier coordinates stay valid, exactly
  // like the existing replaceAll command.
  ranges.sort((a, b) => b.from - a.from || b.to - a.to)
  for (let range of ranges) tr.replace(range.from, range.to, range.insert)

  tr.setMeta(reviewKey, {kind: "close", batchId} as ReviewMeta)

  if (dispatch) dispatch(tr)
  return {
    ok: true, stale: false, dispatched: !!dispatch, replaced,
    batchId, transaction: tr
  }
}
