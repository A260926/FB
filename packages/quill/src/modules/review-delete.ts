import Delta from 'quill-delta';
import type { Op } from 'quill-delta';
import Quill from '../core/quill.js';
import type { EmitterSource } from '../core/emitter.js';
import Module from '../core/module.js';
import type History from './history.js';
import ReviewDeleteMark from '../formats/review-delete.js';
import TextBlot from '../blots/text.js';

/**
 * Optional review-deletion module for Quill.
 *
 * When enabled, every *user* deletion (keyboard Backspace/Delete,
 * selection delete, cut, paste-over-selection and IME composition-start
 * replacement) is intercepted at the Quill mutation boundary and turned
 * into a pending review interval instead of being removed:
 *
 *   - the original content stays in the real document Delta, carrying an
 *     inline `review-delete: <id>` marker format (see
 *     `formats/review-delete.ts`); the text/embed stays visible and
 *     selectable — there is no hidden copy of the document;
 *   - `accept(id)` performs the real deletion of the marked units;
 *   - `reject(id)` removes the marker format and restores plain content;
 *   - every staging/accept/reject change is an ordinary Quill change, so
 *     the built-in History module (Ctrl/Cmd+Z, redo) restores both the
 *     cursor and the marker attributes through its inverse Deltas.
 *
 * External changes arrive through `quill.updateContents(delta, 'api')`
 * (or any non-USER source). The module remaps every pending interval
 * through the applied Delta with the documented half-open rule
 * (`mapSegmentsThroughDelta`), and reconciles marker identity with the
 * actual Delta afterwards, so undo/redo replays and external edits can
 * never desynchronize the registry from the document.
 */

export const REVIEW_DELETE_FORMAT = 'review-delete';
export const REVIEW_DELETE_EVENT = 'review-delete';

/**
 * A half-open interval `[start, end)` in Quill Delta index space
 * (each text UTF-16 unit and each embed counts as one index, exactly as
 * in Quill's own Delta coordinates).
 */
export interface ReviewSegment {
  start: number;
  end: number;
}

export interface ReviewItem {
  /** Stable identity of the review decision; also the marker format value. */
  id: string;
  createdAt: number;
  /**
   * Current half-open segments owned by this item. Usually one segment;
   * an external insertion/deletion inside the interval may split it into
   * several pieces. Coordinates are always in the latest document.
   */
  segments: ReviewSegment[];
}

export interface ReviewExportRange {
  id: string;
  createdAt: number;
  segments: ReviewSegment[];
}

export interface ReviewExport {
  kind: 'quill-review-delete';
  version: 1;
  format: typeof REVIEW_DELETE_FORMAT;
  /** Attribution convention used by this module. */
  boundaryRule: 'half-open [start,end)';
  exportedAt: string;
  ranges: ReviewExportRange[];
}

export type ReviewDeleteEventType = 'stage' | 'accept' | 'reject' | 'change';

export interface ReviewDeleteEventPayload {
  type: ReviewDeleteEventType;
  items: ReviewItem[];
  id?: string;
  item?: ReviewItem;
  delta?: Delta;
}

export interface ReviewDeleteOptions {
  /**
   * Whether deletion interception is active. The module is still loaded
   * and keeps mapping existing ranges while disabled; toggling this only
   * switches the interception of new user deletions.
   * @default true
   */
  enabled: boolean;
  /** Delta attribute / blot name used for markers. */
  format: string;
  /** Prefix for generated review ids. */
  idPrefix: string;
  /** Inject the marker stylesheet into the owner document. */
  injectStyles: boolean;
}

export const REVIEW_DELETE_DEFAULTS: ReviewDeleteOptions = {
  enabled: true,
  format: REVIEW_DELETE_FORMAT,
  idPrefix: 'rd',
  injectStyles: true,
};

/* ------------------------------------------------------------------ */
/* Pure Delta helpers — the documented mapping / export rules          */
/* ------------------------------------------------------------------ */

/**
 * Extract the deleted spans of a change Delta as intervals in the
 * coordinates of the document the Delta is applied to.
 *
 * Walks the Delta operation stream: `retain(n)` and `delete(n)` consume
 * `n` units of the old document; `insert` operations sit at the current
 * cursor but do not advance the old-document cursor.
 */
export function extractDeleteSpans(change: Delta): ReviewSegment[] {
  const spans: ReviewSegment[] = [];
  let pos = 0;
  change.ops.forEach((op: Op) => {
    if (typeof op.delete === 'number') {
      spans.push({ start: pos, end: pos + op.delete });
      pos += op.delete;
    } else if (typeof op.retain === 'number') {
      pos += op.retain;
    }
    // inserts (string or embed) do not consume old-document units
  });
  return spans;
}

/**
 * Rewrite a user deletion Delta into a staging Delta: every numeric
 * `delete(n)` op becomes `retain(n, { [format]: id })`, i.e. the exact
 * same units are traversed (coordinate progression is unchanged) but
 * instead of being removed they receive the review marker. All other
 * operations (inserted paste content, accompanying format retains, …)
 * are preserved verbatim.
 */
export function rewriteDeletesToMarkers(
  change: Delta,
  format: string,
  id: string,
): Delta {
  const staged = new Delta();
  change.ops.forEach((op: Op) => {
    if (typeof op.delete === 'number') {
      staged.retain(op.delete, { [format]: id });
    } else {
      staged.push({
        ...op,
        attributes: op.attributes ? { ...op.attributes } : undefined,
      });
    }
  });
  return staged;
}

/**
 * Map half-open segments through a change Delta (`base` -> next).
 *
 * Boundary attribution — the explicit left-closed / right-open rule:
 *  - A segment owns the old units with indices `start <= i < end`.
 *  - An insertion is new content and is never owned by a segment.
 *    An insertion exactly at `start` (the inclusive left boundary) is
 *    attributed to the left/outside: the mapped start moves past the
 *    inserted units.
 *  - An insertion exactly at `end` (the exclusive right boundary) is
 *    attributed to the right/outside: the mapped end stays before the
 *    inserted units.
 *  - Units removed by a `delete` are dropped; a deletion inside a
 *    segment clips or splits the returned pieces.
 *
 * The returned pieces are in the new document coordinates. `oldLength`
 * lets the walk account for the implicit retained tail of partial
 * Deltas (most `updateContents` Deltas do not retain to the end).
 */
export function mapSegmentsThroughDelta(
  segments: ReadonlyArray<ReviewSegment>,
  change: Delta,
  oldLength?: number,
): ReviewSegment[] {
  const mapped: ReviewSegment[] = [];
  segments.forEach((segment) => {
    mapped.push(...mapSegmentThroughDelta(segment, change, oldLength));
  });
  return mergeAdjacentSegments(mapped);
}

function mapSegmentThroughDelta(
  segment: ReviewSegment,
  change: Delta,
  oldLength?: number,
): ReviewSegment[] {
  const pieces: ReviewSegment[] = [];
  let oldPos = 0; // cursor in the old document
  let newPos = 0; // cursor in the new document
  const { start: segStart, end: segEnd } = segment;

  const intersectRetain = (
    old0: number,
    old1: number,
    new0: number,
    length: number,
  ) => {
    const a = Math.max(segStart, old0);
    const b = Math.min(segEnd, old1);
    if (a < b) {
      pieces.push({
        start: new0 + (a - old0),
        end: new0 + (b - old0),
      });
    }
    return length;
  };

  change.ops.forEach((op: Op) => {
    if (op.insert != null) {
      // Inserted units occupy new coordinates only.
      newPos += opLength(op);
      return;
    }
    if (typeof op.delete === 'number') {
      // Old interval [oldPos, oldPos + delete) is removed.
      oldPos += op.delete;
      return;
    }
    if (typeof op.retain === 'number') {
      const length = op.retain;
      intersectRetain(oldPos, oldPos + length, newPos, length);
      oldPos += length;
      newPos += length;
      return;
    }
    if (typeof op.retain === 'object' && op.retain !== null) {
      // Embed data update: retains a single embed unit.
      intersectRetain(oldPos, oldPos + 1, newPos, 1);
      oldPos += 1;
      newPos += 1;
    }
  });

  // Implicit untouched tail of the old document.
  if (oldLength != null && oldPos < oldLength) {
    intersectRetain(oldPos, oldLength, newPos, oldLength - oldPos);
  }

  return mergeAdjacentSegments(pieces);
}

function opLength(op: Op): number {
  if (op.insert != null) {
    return typeof op.insert === 'string' ? op.insert.length : 1;
  }
  if (typeof op.delete === 'number') return op.delete;
  if (typeof op.retain === 'number') return op.retain;
  return 1;
}

function mergeAdjacentSegments(segments: ReviewSegment[]): ReviewSegment[] {
  const sorted = segments
    .filter((s) => s.end > s.start)
    .sort((a, b) => a.start - b.start);
  const merged: ReviewSegment[] = [];
  sorted.forEach((segment) => {
    const last = merged[merged.length - 1];
    if (last && segment.start <= last.end) {
      last.end = Math.max(last.end, segment.end);
    } else {
      merged.push({ ...segment });
    }
  });
  return merged;
}

/**
 * Scan a document Delta for review marker attributes and group the units
 * carrying each id into maximal contiguous runs.
 *
 * This is the ground-truth index of what is actually marked in the real
 * document (including embeds, which count as one unit).
 */
export function scanMarkerRuns(
  delta: Delta,
  format: string = REVIEW_DELETE_FORMAT,
): Map<string, ReviewSegment[]> {
  const runsById = new Map<string, ReviewSegment[]>();
  let pos = 0;
  delta.ops.forEach((op: Op) => {
    const length = opLength(op);
    if (op.insert != null) {
      const id = op.attributes?.[format];
      if (typeof id === 'string' && id.length > 0) {
        const runs = runsById.get(id) ?? [];
        const last = runs[runs.length - 1];
        if (last && last.end === pos) {
          last.end = pos + length;
        } else {
          runs.push({ start: pos, end: pos + length });
        }
        runsById.set(id, runs);
      }
    }
    pos += length;
  });
  return runsById;
}

/**
 * Build a single change Delta that deletes the given disjoint current
 * coordinate segments (sorted ascending).
 */
export function buildDeleteDelta(
  segments: ReadonlyArray<ReviewSegment>,
): Delta {
  const delta = new Delta();
  let cursor = 0;
  [...segments]
    .sort((a, b) => a.start - b.start)
    .forEach((segment) => {
      delta.retain(Math.max(0, segment.start - cursor));
      delta.delete(segment.end - segment.start);
      cursor = segment.end;
    });
  return delta;
}

/**
 * Build a single change Delta that sets/removes one format over the
 * given disjoint current coordinate segments. Pass `null` to remove the
 * marker format (reject).
 */
export function buildFormatDelta(
  segments: ReadonlyArray<ReviewSegment>,
  format: string,
  value: unknown,
): Delta {
  const delta = new Delta();
  let cursor = 0;
  [...segments]
    .sort((a, b) => a.start - b.start)
    .forEach((segment) => {
      delta.retain(Math.max(0, segment.start - cursor));
      delta.retain(segment.end - segment.start, { [format]: value });
      cursor = segment.end;
    });
  return delta;
}

/**
 * Return a copy of a Delta with every review marker attribute stripped.
 * This is the "clean" export used when review content is published
 * without review metadata.
 */
export function stripReviewMarkers(
  delta: Delta,
  format: string = REVIEW_DELETE_FORMAT,
): Delta {
  return delta.reduce((out: Delta, op: Op) => {
    const attributes = op.attributes ? { ...op.attributes } : undefined;
    if (
      attributes &&
      Object.prototype.hasOwnProperty.call(attributes, format)
    ) {
      delete attributes[format];
    }
    out.push({
      ...op,
      attributes:
        attributes && Object.keys(attributes).length > 0
          ? attributes
          : undefined,
    });
    return out;
  }, new Delta());
}

export function createReviewExport(
  items: ReadonlyArray<ReviewItem>,
): ReviewExport {
  return {
    kind: 'quill-review-delete',
    version: 1,
    format: REVIEW_DELETE_FORMAT,
    boundaryRule: 'half-open [start,end)',
    exportedAt: new Date().toISOString(),
    ranges: items.map((item) => ({
      id: item.id,
      createdAt: item.createdAt,
      segments: item.segments.map((segment) => ({ ...segment })),
    })),
  };
}

const REVIEW_DELETE_CSS = `
.ql-editor .ql-review-delete {
  background-color: rgba(250, 173, 64, 0.30);
  box-shadow: inset 0 -1px 0 rgba(196, 92, 0, 0.65);
  text-decoration: line-through;
  text-decoration-thickness: 1.5px;
  text-decoration-color: #c0392b;
  border-radius: 2px;
  padding: 0 1px;
  cursor: pointer;
  transition: background-color 120ms ease;
}
.ql-editor .ql-review-delete:hover {
  background-color: rgba(250, 173, 64, 0.48);
}
.ql-editor.ql-review-delete-active .ql-review-delete[data-rd-id] {
  background-color: rgba(255, 120, 0, 0.34);
  box-shadow: inset 0 0 0 1px rgba(196, 92, 0, 0.9), inset 0 -1px 0 rgba(196, 92, 0, 0.65);
}
.ql-editor .ql-review-delete.ql-review-delete-embed {
  display: inline-flex;
  align-items: center;
}
`;

const STYLE_ELEMENT_ID = 'ql-review-delete-styles';

function ensureStyles(ownerDocument: Document): void {
  if (ownerDocument.getElementById(STYLE_ELEMENT_ID)) return;
  const style = ownerDocument.createElement('style');
  style.id = STYLE_ELEMENT_ID;
  style.setAttribute('data-ql-module', REVIEW_DELETE_FORMAT);
  style.textContent = REVIEW_DELETE_CSS;
  (ownerDocument.head || ownerDocument.documentElement).appendChild(style);
}

/* ------------------------------------------------------------------ */
/* Module                                                              */
/* ------------------------------------------------------------------ */

export class ReviewDeleteModule extends Module<ReviewDeleteOptions> {
  static DEFAULTS: ReviewDeleteOptions = REVIEW_DELETE_DEFAULTS;

  private items = new Map<string, ReviewItem>();
  private createdAtById = new Map<string, number>();
  private sequence = 0;
  private enabled: boolean;
  private readonly format: string;
  private readonly idPrefix: string;

  private readonly rawUpdateContents: Quill['updateContents'];
  private readonly rawDeleteText: Quill['deleteText'];

  constructor(quill: Quill, options: Partial<ReviewDeleteOptions> = {}) {
    super(quill, { ...REVIEW_DELETE_DEFAULTS, ...options });
    const opts = this.options as ReviewDeleteOptions;
    this.enabled = opts.enabled;
    this.format = opts.format;
    this.idPrefix = opts.idPrefix;

    // Make sure the marker blot exists in the registry this Quill uses
    // (also works with a user-provided restricted registry).
    const registry = quill.options.registry;
    if (!registry.query(this.format)) {
      registry.register(ReviewDeleteMark);
    }
    if (opts.injectStyles) {
      ensureStyles(quill.root.ownerDocument);
    }
    quill.container.classList.toggle('ql-review-delete-enabled', this.enabled);

    // Keep the original mutation entry points before installing wrappers.
    this.rawUpdateContents = quill.updateContents.bind(quill);
    this.rawDeleteText = quill.deleteText.bind(quill);

    quill.updateContents = ((
      delta: Delta | Op[],
      source: EmitterSource = Quill.sources.API,
    ) => this.handleUpdateContents(delta, source)) as Quill['updateContents'];
    quill.deleteText = ((
      index: number | { index: number; length: number },
      length?: number | EmitterSource,
      source?: EmitterSource,
    ) => this.handleDeleteText(index, length, source)) as Quill['deleteText'];

    quill.on(Quill.events.TEXT_CHANGE, this.handleTextChange);
    quill.root.addEventListener('click', this.handleMarkerClick);
    // Capture-phase preemption on the container: runs before Quill's
    // root keydown bindings (registered earlier) and before the browser's
    // native editing default, so plain Backspace/Delete always reach the
    // review pipeline deterministically. Structural (newline-only)
    // deletion spans are deferred to Quill's own line-merge handling.
    quill.container.addEventListener(
      'keydown',
      this.handleKeydownCapture,
      true,
    );

    // Ergonomic access: quill.reviewDelete
    (quill as Quill & { reviewDelete?: ReviewDeleteModule }).reviewDelete =
      this;
  }

  /* ---------------------------- public API ---------------------------- */

  /** Enable/disable interception of new user deletions. */
  enable(enabled = true): void {
    this.enabled = enabled;
    this.quill.container.classList.toggle('ql-review-delete-enabled', enabled);
    this.emit({ type: 'change' });
  }

  disable(): void {
    this.enable(false);
  }

  isEnabled(): boolean {
    return this.enabled;
  }

  /** All pending review items, ordered by their first segment position. */
  getItems(): ReviewItem[] {
    return Array.from(this.items.values())
      .map((item) => this.cloneItem(item))
      .sort((a, b) => a.segments[0]?.start - b.segments[0]?.start);
  }

  /** Alias for `getItems()` — the pending review intervals. */
  getRanges(): ReviewItem[] {
    return this.getItems();
  }

  getItem(id: string): ReviewItem | undefined {
    const item = this.items.get(id);
    return item ? this.cloneItem(item) : undefined;
  }

  /**
   * Programmatically stage an arbitrary current-document range as a
   * pending review item. This is the same operation the interceptor
   * performs for user deletions and is useful for integrations/tests.
   */
  stageRange(
    index: number,
    length: number,
    options: { id?: string; source?: EmitterSource } = {},
  ): ReviewItem {
    if (!Number.isFinite(index) || !Number.isFinite(length) || length <= 0) {
      throw new Error(
        `[${this.format}] stageRange expects index >= 0 and length > 0`,
      );
    }
    const id = options.id ?? this.nextId();
    if (this.items.has(id)) {
      throw new Error(`[${this.format}] review id already exists: ${id}`);
    }
    const segments: ReviewSegment[] = [{ start: index, end: index + length }];
    this.registerItem(id, segments);
    const marked = new Delta()
      .retain(index)
      .retain(length, { [this.format]: id });
    this.applyStage(id, marked, options.source ?? Quill.sources.USER);
    return (
      this.getItem(id) ?? {
        id,
        createdAt: this.createdAtById.get(id) ?? Date.now(),
        segments,
      }
    );
  }

  /**
   * Accept one review item: the marked content is really deleted.
   * Returns the applied Delta (or `null` when the id is unknown).
   * The change is recorded by History, so it is undoable and undo
   * restores the text together with its marker.
   */
  accept(id: string): Delta | null {
    const item = this.items.get(id);
    if (!item) return null;
    const segments = this.currentMarkerSegments(id) ?? item.segments;
    if (segments.length === 0) {
      this.items.delete(id);
      return new Delta();
    }
    const change = this.rawUpdateContents(
      buildDeleteDelta(segments),
      Quill.sources.USER,
    );
    this.emit({ type: 'accept', id, delta: change });
    return change;
  }

  /** Accept every pending item. */
  acceptAll(): Array<{ id: string; delta: Delta }> {
    return this.getItems()
      .map((item) => {
        const delta = this.accept(item.id);
        return delta ? { id: item.id, delta } : null;
      })
      .filter((entry): entry is { id: string; delta: Delta } => entry !== null);
  }

  /**
   * Reject one review item: the marker format is removed and the
   * original content returns to ordinary (unmarked) content.
   * The change is recorded by History and is undoable.
   */
  reject(id: string): Delta | null {
    const item = this.items.get(id);
    if (!item) return null;
    const segments = this.currentMarkerSegments(id) ?? item.segments;
    if (segments.length === 0) {
      this.items.delete(id);
      return new Delta();
    }
    const change = this.rawUpdateContents(
      buildFormatDelta(segments, this.format, null),
      Quill.sources.USER,
    );
    this.emit({ type: 'reject', id, delta: change });
    return change;
  }

  /** Reject every pending item (markers removed, content kept). */
  rejectAll(): Array<{ id: string; delta: Delta }> {
    return this.getItems()
      .map((item) => {
        const delta = this.reject(item.id);
        return delta ? { id: item.id, delta } : null;
      })
      .filter((entry): entry is { id: string; delta: Delta } => entry !== null);
  }

  /**
   * Entry point for external changes (e.g. a second editor forwarding
   * its `text-change` Delta). Equivalent to
   * `quill.updateContents(delta, Quill.sources.API)`; pending ranges are
   * remapped through the Delta mapping pipeline.
   */
  applyExternalChange(delta: Delta | Op[]): Delta {
    return this.rawUpdateContents(
      delta instanceof Delta ? delta : new Delta(delta),
      Quill.sources.API,
    );
  }

  /** Current document Delta including review marker attributes. */
  exportDelta(): Delta {
    return this.quill.getContents();
  }

  /** Current document Delta with all review marker attributes stripped. */
  exportCleanDelta(): Delta {
    return stripReviewMarkers(this.quill.getContents(), this.format);
  }

  /** Sidecar export of the pending review intervals. */
  exportReview(): ReviewExport {
    return createReviewExport(this.getItems());
  }

  /** Subscribe to module events; returns an unsubscribe function. */
  on(handler: (payload: ReviewDeleteEventPayload) => void): () => void {
    const listener = (payload: ReviewDeleteEventPayload) => handler(payload);
    this.quill.on(
      REVIEW_DELETE_EVENT,
      listener as (...args: unknown[]) => void,
    );
    return () => {
      this.quill.off(
        REVIEW_DELETE_EVENT,
        listener as (...args: unknown[]) => void,
      );
    };
  }

  /** Highlight the marker belonging to an item (adds an active class). */
  highlight(id: string | null): void {
    this.quill.root
      .querySelectorAll<HTMLElement>(`.ql-review-delete[data-rd-id]`)
      .forEach((node) => {
        node.classList.toggle(
          'ql-review-delete-active',
          id != null && node.getAttribute('data-rd-id') === id,
        );
      });
    this.quill.root.classList.toggle('ql-review-delete-active', id != null);
  }

  /** Restore Quill's original methods and detach listeners. */
  destroy(): void {
    this.quill.off(Quill.events.TEXT_CHANGE, this.handleTextChange);
    this.quill.root.removeEventListener('click', this.handleMarkerClick);
    this.quill.container.removeEventListener(
      'keydown',
      this.handleKeydownCapture,
      true,
    );
    const quillWithPatches = this.quill as unknown as Record<string, unknown>;
    delete quillWithPatches.updateContents;
    delete quillWithPatches.deleteText;
    delete (this.quill as Quill & { reviewDelete?: ReviewDeleteModule })
      .reviewDelete;
  }

  /* --------------------------- internals ---------------------------- */

  private nextId(): string {
    this.sequence += 1;
    return `${this.idPrefix}_${this.sequence}`;
  }

  private registerItem(id: string, segments: ReviewSegment[]): ReviewItem {
    const item: ReviewItem = {
      id,
      createdAt: Date.now(),
      segments: segments.map((segment) => ({ ...segment })),
    };
    this.items.set(id, item);
    if (!this.createdAtById.has(id)) {
      this.createdAtById.set(id, item.createdAt);
    }
    return item;
  }

  private applyStage(
    id: string,
    stagedDelta: Delta,
    source: EmitterSource,
  ): Delta {
    // The TEXT_CHANGE listener reconciles positions/identity while this
    // call is synchronous.
    const change = this.rawUpdateContents(stagedDelta, source);
    this.emit({ type: 'stage', id, item: this.getItem(id) });
    return change;
  }

  private currentMarkerSegments(id: string): ReviewSegment[] | undefined {
    return scanMarkerRuns(this.quill.getContents(), this.format).get(id);
  }

  /**
   * A deletion span is reviewable when it covers at least one real
   * content unit (text other than a line break, or an embed). A span
   * consisting solely of a structural newline (e.g. Backspace at the
   * start of a line merging two paragraphs) cannot carry an inline
   * marker; such a gesture is executed natively instead of producing an
   * empty/half review interval.
   */
  private hasMarkableUnit(segment: ReviewSegment): boolean {
    const slice = this.quill.getContents(
      segment.start,
      segment.end - segment.start,
    );
    return slice.ops.some((op: Op) => {
      if (op.insert == null) return false;
      if (typeof op.insert === 'object') return true;
      return op.insert.replace(/\n/g, '').length > 0;
    });
  }

  private isHistoryReplay(): boolean {
    const history = this.quill.history as History | undefined;
    return (
      history != null &&
      (history as unknown as { ignoreChange?: boolean }).ignoreChange === true
    );
  }

  private handleUpdateContents(
    deltaInput: Delta | Op[],
    source: EmitterSource,
  ): Delta {
    const delta =
      deltaInput instanceof Delta ? deltaInput : new Delta(deltaInput);
    if (
      !this.enabled ||
      this.isHistoryReplay() ||
      source !== Quill.sources.USER
    ) {
      return this.rawUpdateContents(delta, source);
    }
    const spans = extractDeleteSpans(delta);
    if (spans.length === 0) {
      return this.rawUpdateContents(delta, source);
    }
    if (!spans.some((span) => this.hasMarkableUnit(span))) {
      // Structural-only deletion (paragraph merge): keep native behavior.
      return this.rawUpdateContents(delta, source);
    }
    const id = this.nextId();
    const staged = rewriteDeletesToMarkers(delta, this.format, id);
    this.registerItem(id, spans);
    return this.applyStage(id, staged, source);
  }

  private handleDeleteText(
    index: number | { index: number; length: number },
    length?: number | EmitterSource,
    source?: EmitterSource,
  ): Delta {
    let start: number;
    let deleteLength: number;
    let resolvedSource: EmitterSource;
    if (typeof (index as { index?: number }).index === 'number') {
      const range = index as { index: number; length: number };
      start = range.index;
      deleteLength = range.length;
      resolvedSource =
        typeof length === 'string' ? length : source ?? Quill.sources.USER;
    } else {
      start = index as number;
      deleteLength = typeof length === 'number' ? length : 0;
      resolvedSource =
        typeof length === 'string' ? length : source ?? Quill.sources.API;
    }

    if (
      !this.enabled ||
      this.isHistoryReplay() ||
      resolvedSource !== Quill.sources.USER ||
      deleteLength <= 0
    ) {
      return this.rawDeleteText(start, deleteLength, resolvedSource);
    }

    const span: ReviewSegment = { start, end: start + deleteLength };
    if (!this.hasMarkableUnit(span)) {
      return this.rawDeleteText(start, deleteLength, resolvedSource);
    }
    return this.stageUserSpan(span, resolvedSource);
  }

  /**
   * Register one atomic review item for a user deletion span and apply the
   * marker format through the original (unpatched) mutation entry point.
   */
  private stageUserSpan(
    span: ReviewSegment,
    source: EmitterSource = Quill.sources.USER,
  ): Delta {
    const id = this.nextId();
    this.registerItem(id, [span]);
    const staged = new Delta()
      .retain(span.start)
      .retain(span.end - span.start, { [this.format]: id });
    return this.applyStage(id, staged, source);
  }

  /**
   * Capture-phase preemption for Backspace/Delete. Mirrors Quill's
   * collapsed-key unit accounting (astral pairs count as two units) and
   * turns the intended deletion span into a pending review item.
   * Structural newline-only spans (paragraph merge at a line boundary)
   * are left to Quill's native keyboard handling.
   */
  private handleKeydownCapture = (event: KeyboardEvent): void => {
    if (!this.enabled) return;
    if (
      event.defaultPrevented ||
      event.isComposing ||
      event.keyCode === 229 ||
      event.ctrlKey ||
      event.metaKey ||
      event.altKey
    ) {
      return;
    }
    if (event.key !== 'Backspace' && event.key !== 'Delete') return;
    const { quill } = this;
    const range = quill.getSelection();
    if (range == null || !quill.hasFocus()) return;

    let span: ReviewSegment | null = null;

    if (range.length > 0) {
      span = { start: range.index, end: range.index + range.length };
    } else if (event.key === 'Backspace') {
      const [leaf, offset] = quill.getLeaf(range.index);
      let length = 1;
      if (leaf instanceof TextBlot) {
        const prefix = leaf.value().slice(0, offset);
        if (/[\uD800-\uDBFF][\uDC00-\uDFFF]$/.test(prefix)) length = 2;
      }
      const end = range.index;
      const start = Math.max(0, end - length);
      if (start < end) span = { start, end };
    } else {
      const [leaf, offset] = quill.getLeaf(range.index);
      let length = 1;
      if (leaf instanceof TextBlot) {
        const suffix = leaf.value().slice(offset);
        if (/^[\uD800-\uDBFF][\uDC00-\uDFFF]/.test(suffix)) length = 2;
      }
      const start = range.index;
      const end = Math.min(quill.getLength(), start + length);
      if (end > start) span = { start, end };
    }

    if (span == null || !this.hasMarkableUnit(span)) return;

    event.preventDefault();
    event.stopPropagation();
    this.stageUserSpan(span, Quill.sources.USER);
  };

  private handleTextChange = (change: Delta, oldDelta: Delta): void => {
    // 1. Move every pending interval through the applied Delta using the
    //    explicit half-open mapping rule.
    if (change && change.ops.length > 0) {
      const oldLength = oldDelta?.length();
      this.items.forEach((item) => {
        item.segments = mapSegmentsThroughDelta(
          item.segments,
          change,
          oldLength,
        );
      });
    }

    // 2. Reconcile identity with the marker attributes actually present
    //    in the real Delta. This covers accept/reject (markers gone),
    //    undo/redo replay (markers return with the same id) and external
    //    deltas that carry marker attributes.
    const markers = scanMarkerRuns(this.quill.getContents(), this.format);
    this.items.forEach((_item, id) => {
      if (!markers.has(id)) {
        this.items.delete(id);
      }
    });
    markers.forEach((segments, id) => {
      if (!this.items.has(id)) {
        this.items.set(id, {
          id,
          createdAt: this.createdAtById.get(id) ?? Date.now(),
          segments,
        });
      }
    });

    this.emit({ type: 'change' });
  };

  private handleMarkerClick = (event: MouseEvent): void => {
    const target = event.target as Node | null;
    if (!(target instanceof Element)) return;
    const marker = target.closest<HTMLElement>(`.ql-review-delete[data-rd-id]`);
    if (!marker || !this.quill.root.contains(marker)) return;
    const id = marker.getAttribute('data-rd-id');
    if (id) {
      this.highlight(id);
      this.emit({ type: 'change', id, item: this.getItem(id) });
    }
  };

  private cloneItem(item: ReviewItem): ReviewItem {
    return {
      id: item.id,
      createdAt: item.createdAt,
      segments: item.segments.map((segment) => ({ ...segment })),
    };
  }

  private emit(payload: Omit<ReviewDeleteEventPayload, 'items'>): void {
    const full: ReviewDeleteEventPayload = {
      ...payload,
      items: this.getItems(),
    };
    this.quill.emitter.emit(REVIEW_DELETE_EVENT, full);
  }
}

export default ReviewDeleteModule;
