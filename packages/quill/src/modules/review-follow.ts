import type Delta from 'quill-delta';
import Module from '../core/module.js';
import Emitter from '../core/emitter.js';
import Quill from '../core/quill.js';
import type { EmitterSource } from '../core/emitter.js';
import { Range } from '../core/selection.js';

/**
 * A selection range in Quill's `{ index, length }` coordinate space.
 * `index` is the start offset and `index + length` is the exclusive end.
 */
export interface ReviewSelectionRange {
  index: number;
  length: number;
}

/**
 * A local collaborator selection message. Messages are produced by the host
 * application (no network transport is built into the module). The `range`
 * is expressed against the document text at the time the message was sent.
 */
export interface ReviewSelectionMessage {
  /** Caller-assigned stable id of the collaborator. */
  peerId: string;
  /** Session the peer currently has open; messages from older sessions are ignored. */
  sessionId: string;
  /** Monotonic sequence number, restarting at every new session. */
  seq: number;
  range: ReviewSelectionRange;
}

export interface ReviewPeerProfile {
  name: string;
  /** Any CSS color; falls back to the module palette when omitted. */
  color?: string;
}

export type ReviewFollowStatus = 'idle' | 'following' | 'paused';

export interface ReviewPeerSnapshot {
  peerId: string;
  name: string;
  color: string;
  sessionId: string | null;
  lastSeq: number | null;
  range: ReviewSelectionRange | null;
}

export interface ReviewFollowSnapshot {
  targetPeerId: string | null;
  status: ReviewFollowStatus;
  paused: boolean;
  peers: ReviewPeerSnapshot[];
}

export interface ReviewFollowOptions {
  /** Colors assigned to peers registered without an explicit color. */
  palette?: string[];
  /** Whether local editing/navigation gestures pause follow. */
  autoPause?: boolean;
  /** Extra space (px) kept between the target end and the viewport edge. */
  scrollMargin?: number;
  /** Called whenever the follow state or peer set changes. */
  onStateChange?: (snapshot: ReviewFollowSnapshot) => void;
}

interface RectLike {
  top: number;
  right: number;
  bottom: number;
  left: number;
}

interface PlacedRect {
  left: number;
  top: number;
  width: number;
  height: number;
}

interface PeerLayout {
  collapsed: boolean;
  /** One real rectangle per visible line fragment, in layer-local coordinates. */
  lineRects: PlacedRect[];
  /** Collapsed caret bar, in layer-local coordinates. */
  caret: PlacedRect | null;
  /** Viewport-space rect of the range end, used for follow scrolling. */
  endRect: RectLike | null;
  /** Label anchor in layer-local coordinates. */
  labelAnchor: { x: number; y: number } | null;
}

interface PeerState {
  peerId: string;
  name: string;
  color: string;
  sessionId: string | null;
  lastSeq: number | null;
  range: ReviewSelectionRange | null;
  group: HTMLDivElement;
}

const DEFAULT_PALETTE = [
  '#2563eb',
  '#dc2626',
  '#16a34a',
  '#d97706',
  '#9333ea',
  '#0891b2',
  '#db2777',
  '#65a30d',
];

const STYLE_ELEMENT_ID = 'ql-review-follow-styles';
const STYLE_ATTRIBUTE = 'data-ql-review-follow-style';

const MODULE_STYLES = `
.ql-review-follow-layer {
  position: absolute;
  left: 0;
  top: 0;
  right: 0;
  bottom: 0;
  overflow: hidden;
  pointer-events: none;
  z-index: 8;
}
.ql-review-follow-peer {
  position: absolute;
  left: 0;
  top: 0;
  width: 100%;
  height: 100%;
}
.ql-review-follow-range {
  position: absolute;
  box-sizing: border-box;
  border-radius: 2px;
}
.ql-review-follow-caret {
  position: absolute;
  box-sizing: border-box;
  border-radius: 1px;
}
.ql-review-follow-label {
  position: absolute;
  left: 0;
  top: 0;
  display: inline-flex;
  align-items: center;
  max-width: 100%;
  padding: 1px 7px;
  border-radius: 4px;
  font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Helvetica, Arial, sans-serif;
  font-size: 11px;
  font-weight: 600;
  line-height: 1.5;
  color: #ffffff;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
  box-shadow: 0 1px 3px rgba(0, 0, 0, 0.28);
  will-change: transform;
}
.ql-review-follow-label-dot {
  flex: none;
  width: 7px;
  height: 7px;
  margin-right: 5px;
  border-radius: 50%;
  background: rgba(255, 255, 255, 0.92);
}
`;

// One shared stylesheet per document, ref-counted across editor instances.
const styleRefCounts = new WeakMap<Document, number>();

function acquireStyles(doc: Document): HTMLStyleElement {
  const count = styleRefCounts.get(doc) ?? 0;
  styleRefCounts.set(doc, count + 1);
  let style = doc.getElementById(STYLE_ELEMENT_ID) as HTMLStyleElement | null;
  if (style == null) {
    style = doc.createElement('style');
    style.id = STYLE_ELEMENT_ID;
    style.setAttribute(STYLE_ATTRIBUTE, '');
    style.textContent = MODULE_STYLES;
    doc.head.appendChild(style);
  }
  return style;
}

function releaseStyles(doc: Document) {
  const count = (styleRefCounts.get(doc) ?? 1) - 1;
  if (count <= 0) {
    styleRefCounts.delete(doc);
    doc.getElementById(STYLE_ELEMENT_ID)?.remove();
  } else {
    styleRefCounts.set(doc, count);
  }
}

function clamp(value: number, min: number, max: number): number {
  return Math.min(max, Math.max(min, value));
}

/** Convert #rgb / #rrggbb / rgb() / rgba() to an rgba() string with the given alpha. */
function withAlpha(color: string, alpha: number): string {
  const trimmed = color.trim();
  const hex = /^#([0-9a-f]{3}|[0-9a-f]{6})$/i.exec(trimmed);
  if (hex) {
    let digits = hex[1];
    if (digits.length === 3) {
      digits = digits
        .split('')
        .map((ch) => ch + ch)
        .join('');
    }
    const r = parseInt(digits.slice(0, 2), 16);
    const g = parseInt(digits.slice(2, 4), 16);
    const b = parseInt(digits.slice(4, 6), 16);
    return `rgba(${r}, ${g}, ${b}, ${alpha})`;
  }
  const rgb = /^rgba?\(([^)]+)\)$/i.exec(trimmed);
  if (rgb) {
    const parts = rgb[1]
      .split(',')
      .map((part) => Number.parseFloat(part.trim()));
    if (
      parts.length >= 3 &&
      parts.slice(0, 3).every((n) => Number.isFinite(n))
    ) {
      return `rgba(${parts[0]}, ${parts[1]}, ${parts[2]}, ${alpha})`;
    }
  }
  return trimmed;
}

function intersectRect(rect: RectLike, clip: RectLike): RectLike | null {
  const left = Math.max(rect.left, clip.left);
  const top = Math.max(rect.top, clip.top);
  const right = Math.min(rect.right, clip.right);
  const bottom = Math.min(rect.bottom, clip.bottom);
  if (right <= left || bottom <= top) return null;
  return { left, top, right, bottom };
}

/**
 * ReviewFollow renders local collaborator selections as independent,
 * non-editable decorations and optionally follows one peer by scrolling the
 * editor viewport. It never calls `setSelection`, focuses the editor, or
 * mutates document contents, so the local editing position is preserved.
 */
class ReviewFollow extends Module<ReviewFollowOptions> {
  static DEFAULTS: ReviewFollowOptions = {
    palette: DEFAULT_PALETTE,
    autoPause: true,
    scrollMargin: 4,
    onStateChange: undefined,
  };

  private cfg: ReviewFollowOptions;
  private doc: Document;
  private win: Window;
  private layer: HTMLDivElement;
  private resizeObserver: ResizeObserver | null = null;

  private peers = new Map<string, PeerState>();
  private targetPeerId: string | null = null;
  private paused = false;
  private destroyed = false;

  // Frame coalescing / generation guard. A scheduled frame captures the
  // generation it belongs to; structural changes bump the generation and
  // cancel the pending frame so stale frames can never paint or scroll.
  private rafId: number | null = null;
  private generation = 0;

  constructor(quill: Quill, options: Partial<ReviewFollowOptions> = {}) {
    super(quill, {
      ...ReviewFollow.DEFAULTS,
      ...options,
    } as ReviewFollowOptions);
    this.cfg = { ...ReviewFollow.DEFAULTS, ...options };
    this.doc = quill.root.ownerDocument;
    this.win = this.doc.defaultView ?? window;
    acquireStyles(this.doc);

    this.layer = this.doc.createElement('div');
    this.layer.className = 'ql-review-follow-layer';
    this.layer.setAttribute('data-review-follow-layer', '');
    this.layer.setAttribute('aria-hidden', 'true');
    quill.container.appendChild(this.layer);

    this.bindListeners();

    if (typeof ResizeObserver !== 'undefined') {
      this.resizeObserver = new ResizeObserver(() => {
        this.scheduleLayout();
      });
      this.resizeObserver.observe(quill.root);
      this.resizeObserver.observe(quill.container);
    }

    // Web fonts / late embeds can change line boxes after the first frame.
    this.doc.fonts?.ready
      .then(() => {
        if (!this.destroyed) this.scheduleLayout();
      })
      .catch(() => {
        // Font loading is best-effort; scroll/resize/text events still re-layout.
      });

    this.scheduleLayout();
    this.emitChange();
  }

  // ------------------------------------------------------------------ public API

  /** Register (or update) the display name and color of a peer. */
  registerPeer(peerId: string, profile: ReviewPeerProfile | string): void {
    if (this.destroyed) return;
    const existing = this.peers.get(peerId);
    const name = typeof profile === 'string' ? profile : profile.name;
    const explicitColor =
      typeof profile === 'string' ? undefined : profile.color;
    const color =
      explicitColor ??
      existing?.color ??
      this.cfg.palette?.[this.peers.size % (this.cfg.palette?.length || 1)] ??
      DEFAULT_PALETTE[0];

    if (existing) {
      existing.name = name;
      existing.color = color;
      this.paintPeer(
        existing,
        this.computeLayout(existing, this.layer.getBoundingClientRect()),
      );
    } else {
      const group = this.doc.createElement('div');
      group.className = 'ql-review-follow-peer';
      group.setAttribute('data-review-peer-id', peerId);
      group.setAttribute('aria-hidden', 'true');
      this.layer.appendChild(group);
      this.peers.set(peerId, {
        peerId,
        name,
        color,
        sessionId: null,
        lastSeq: null,
        range: null,
        group,
      });
    }
    this.emitChange();
  }

  /**
   * Explicitly open (or restart) a session for a peer. Seq numbering restarts
   * and any range from the previous session is cleared immediately.
   */
  openSession(peerId: string, sessionId: string): void {
    if (this.destroyed) return;
    const peer = this.ensurePeer(peerId);
    peer.sessionId = sessionId;
    peer.lastSeq = null;
    peer.range = null;
    peer.group.replaceChildren();
    this.bumpFrameGeneration();
    this.scheduleLayout();
    this.emitChange();
  }

  /**
   * Ingest a local collaborator selection message. Returns true when the
   * message was accepted, false when it was stale (old session / old seq /
   * malformed / module destroyed).
   */
  receiveMessage(message: ReviewSelectionMessage): boolean {
    if (this.destroyed || message == null) return false;
    const { peerId, sessionId, seq, range } = message;
    if (typeof peerId !== 'string' || peerId.length === 0) return false;
    if (typeof sessionId !== 'string' || sessionId.length === 0) return false;
    if (typeof seq !== 'number' || !Number.isFinite(seq)) return false;
    if (
      range == null ||
      typeof range.index !== 'number' ||
      typeof range.length !== 'number' ||
      !Number.isFinite(range.index) ||
      !Number.isFinite(range.length) ||
      range.length < 0
    ) {
      return false;
    }

    const peer = this.peers.get(peerId);
    // A peer must explicitly open a session before messages are accepted.
    if (peer == null || peer.sessionId === null) return false;
    // Late messages from a previous session are invalid.
    if (peer.sessionId !== sessionId) return false;
    // Within one session only strictly increasing seq values are accepted.
    if (peer.lastSeq !== null && seq <= peer.lastSeq) return false;

    peer.lastSeq = seq;
    peer.range = this.normalizeRange({
      index: range.index,
      length: range.length,
    });
    this.scheduleLayout();
    this.emitChange();
    return true;
  }

  /** Start following a peer, or stop following when no id is given. */
  follow(peerId: string | null = null): void {
    if (this.destroyed) return;
    if (peerId != null && !this.peers.has(peerId)) {
      this.ensurePeer(peerId);
    }
    this.targetPeerId = peerId;
    this.paused = false;
    // Invalidate any frame that still carries the previous target's result.
    this.bumpFrameGeneration();
    this.scheduleLayout();
    this.emitChange();
  }

  /** Stop following the current target (decorations remain visible). */
  stopFollow(): void {
    this.follow(null);
  }

  /** Pause automatic scrolling (decorations keep updating). */
  pause(reason?: string): void {
    if (this.destroyed || this.targetPeerId == null || this.paused) return;
    this.paused = true;
    this.emitChange();
    // `reason` is reserved for host diagnostics / future telemetry.
    void reason;
  }

  /** Resume following the latest position of the current target. */
  resume(): void {
    if (this.destroyed || this.targetPeerId == null || !this.paused) return;
    this.paused = false;
    this.scheduleLayout();
    this.emitChange();
  }

  /** Remove a collaborator and all of its decorations. */
  removePeer(peerId: string): void {
    if (this.destroyed) return;
    const peer = this.peers.get(peerId);
    if (peer == null) return;
    peer.group.remove();
    this.peers.delete(peerId);
    if (this.targetPeerId === peerId) {
      this.targetPeerId = null;
      this.paused = false;
    }
    this.bumpFrameGeneration();
    this.scheduleLayout();
    this.emitChange();
  }

  /** Current mapped range for a peer (in current document coordinates). */
  getPeerRange(peerId: string): ReviewSelectionRange | null {
    return this.peers.get(peerId)?.range ?? null;
  }

  /** Snapshot of the module state for UI / tests. */
  getState(): ReviewFollowSnapshot {
    return {
      targetPeerId: this.targetPeerId,
      paused: this.paused,
      status: this.currentStatus(),
      peers: Array.from(this.peers.values()).map((peer) => ({
        peerId: peer.peerId,
        name: peer.name,
        color: peer.color,
        sessionId: peer.sessionId,
        lastSeq: peer.lastSeq,
        range: peer.range ? { ...peer.range } : null,
      })),
    };
  }

  /** Immediately run a layout pass (mostly useful for tests / host integration). */
  refresh(): void {
    if (this.destroyed) return;
    this.cancelFrame();
    this.layout();
  }

  /** Release every node and listener created by this module instance. */
  destroy(): void {
    if (this.destroyed) return;
    this.destroyed = true;
    this.generation += 1;
    this.cancelFrame();
    this.teardownListeners();
    this.resizeObserver?.disconnect();
    this.resizeObserver = null;
    this.layer.remove();
    releaseStyles(this.doc);
    this.quill.container.removeAttribute('data-review-follow-target');
    this.quill.container.removeAttribute('data-review-follow-state');
    this.peers.clear();
  }

  // ------------------------------------------------------------------ listeners

  private bindListeners() {
    this.quill.on(Emitter.events.TEXT_CHANGE, this.handleTextChange);
    this.quill.on(Emitter.events.SELECTION_CHANGE, this.handleSelectionChange);
    this.quill.root.addEventListener('wheel', this.handleWheel, {
      passive: true,
    });
    this.quill.root.addEventListener('touchmove', this.handleTouchMove, {
      passive: true,
    });
    this.quill.root.addEventListener('pointerdown', this.handlePointerDown);
    this.quill.root.addEventListener('keydown', this.handleKeyDown);
    this.quill.root.addEventListener(
      'compositionstart',
      this.handleCompositionStart,
    );
    this.quill.root.addEventListener('scroll', this.handleScroll, {
      passive: true,
    });
    this.win.addEventListener('resize', this.handleViewportChange);
    // Capture-phase scroll also covers scrolling ancestors / the page.
    this.win.addEventListener('scroll', this.handleScroll, true);
  }

  private teardownListeners() {
    this.quill.off(Emitter.events.TEXT_CHANGE, this.handleTextChange);
    this.quill.off(Emitter.events.SELECTION_CHANGE, this.handleSelectionChange);
    this.quill.root.removeEventListener('wheel', this.handleWheel);
    this.quill.root.removeEventListener('touchmove', this.handleTouchMove);
    this.quill.root.removeEventListener('pointerdown', this.handlePointerDown);
    this.quill.root.removeEventListener('keydown', this.handleKeyDown);
    this.quill.root.removeEventListener(
      'compositionstart',
      this.handleCompositionStart,
    );
    this.quill.root.removeEventListener('scroll', this.handleScroll);
    this.win.removeEventListener('resize', this.handleViewportChange);
    this.win.removeEventListener('scroll', this.handleScroll, true);
  }

  private handleTextChange = (
    change: Delta,
    _oldContents: Delta,
    source: EmitterSource,
  ) => {
    this.mapRangesThroughDelta(change);
    // Only genuine local edits take over; API/applied collaboration updates do not.
    if (this.cfg.autoPause && source === Quill.sources.USER) {
      this.pause('text-change');
    }
    this.scheduleLayout();
  };

  private handleSelectionChange = (
    range: Range | null,
    _oldRange: Range | null,
    source: EmitterSource,
  ) => {
    // A null range means focus left the editor (e.g. a control button); it is
    // not a local selection move inside the document.
    if (this.cfg.autoPause && source === Quill.sources.USER && range != null) {
      this.pause('selection-change');
    }
  };

  private handleWheel = (event: WheelEvent) => {
    if (event.deltaX !== 0 || event.deltaY !== 0) {
      this.pause('wheel');
    }
  };

  private handleTouchMove = () => {
    this.pause('touch');
  };

  private handlePointerDown = () => {
    this.pause('pointer');
  };

  private handleKeyDown = () => {
    this.pause('keydown');
  };

  private handleCompositionStart = () => {
    this.pause('composition');
  };

  private handleScroll = () => {
    // Scroll events only trigger repositioning; programmatic follow scrolling
    // therefore can never be mistaken for a manual takeover.
    this.scheduleLayout();
  };

  private handleViewportChange = () => {
    this.scheduleLayout();
  };

  // ------------------------------------------------------------------ state helpers

  private currentStatus(): ReviewFollowStatus {
    if (this.targetPeerId == null) return 'idle';
    return this.paused ? 'paused' : 'following';
  }

  private emitChange() {
    const status = this.currentStatus();
    this.quill.container.setAttribute(
      'data-review-follow-target',
      this.targetPeerId ?? '',
    );
    this.quill.container.setAttribute('data-review-follow-state', status);
    this.cfg.onStateChange?.(this.getState());
  }

  private ensurePeer(peerId: string): PeerState {
    const existing = this.peers.get(peerId);
    if (existing) return existing;
    this.registerPeer(peerId, { name: peerId });
    return this.peers.get(peerId) as PeerState;
  }

  private normalizeRange(range: ReviewSelectionRange): ReviewSelectionRange {
    const docLength = Math.max(1, this.quill.getLength());
    const maxPosition = docLength - 1;
    const index = clamp(Math.trunc(range.index), 0, maxPosition);
    const end = clamp(
      Math.trunc(range.index) + Math.max(0, Math.trunc(range.length)),
      index,
      maxPosition,
    );
    return { index, length: end - index };
  }

  /**
   * Move every stored range through an applied Delta. Endpoint bias follows
   * the review protocol: the start is right-biased (priority=false in
   * quill-delta terms, so an insertion at the boundary moves it forward),
   * the end is left-biased (priority=true, so it stays before the insertion),
   * and a collapsed caret is right-biased. Embeds occupy a single Delta unit.
   */
  private mapRangesThroughDelta(change: Delta) {
    for (const peer of this.peers.values()) {
      if (peer.range == null) continue;
      const { index, length } = peer.range;
      const end = index + length;
      const newStart = change.transformPosition(index, false);
      const newEnd =
        length === 0
          ? change.transformPosition(end, false)
          : change.transformPosition(end, true);
      peer.range = this.normalizeRange({
        index: newStart,
        length: Math.max(0, newEnd - newStart),
      });
    }
  }

  // ------------------------------------------------------------------ frame scheduling

  private cancelFrame() {
    if (this.rafId !== null) {
      this.win.cancelAnimationFrame(this.rafId);
      this.rafId = null;
    }
  }

  private bumpFrameGeneration() {
    this.generation += 1;
    this.cancelFrame();
  }

  private scheduleLayout() {
    if (this.destroyed) return;
    this.cancelFrame();
    const generation = this.generation;
    this.rafId = this.win.requestAnimationFrame(() => {
      this.rafId = null;
      if (this.destroyed || generation !== this.generation) return;
      this.layout();
    });
  }

  // ------------------------------------------------------------------ layout / painting

  private layout() {
    if (this.destroyed) return;
    const layerRect = this.layer.getBoundingClientRect();

    // Scroll the current target first, using its end rect measured before the
    // scroll, so the decorations painted in this same frame already line up
    // with the new scroll position.
    if (this.targetPeerId != null && !this.paused) {
      const target = this.peers.get(this.targetPeerId);
      if (target?.range != null) {
        const targetLayout = this.computeLayout(target, layerRect);
        if (targetLayout?.endRect) {
          this.scrollEndIntoView(targetLayout.endRect);
        }
      }
    }

    for (const peer of this.peers.values()) {
      const layout =
        peer.range == null ? null : this.computeLayout(peer, layerRect);
      this.paintPeer(peer, layout);
    }
    this.emitChange();
  }

  /**
   * Compute real per-line rectangles for a range. Multi-line selections are
   * decomposed with Range#getClientRects (one rect per line fragment) instead
   * of using the single bounding rect of the whole range, which would paint
   * over the blank gaps between lines.
   */
  private computeLayout(
    peer: PeerState,
    layerRect: DOMRect,
  ): PeerLayout | null {
    if (peer.range == null) return null;
    const normalized = this.normalizeRange(peer.range);
    peer.range = normalized;
    const { index, length } = normalized;
    const endIndex = index + length;

    const rootRect = this.quill.root.getBoundingClientRect();
    const clip: RectLike = {
      top: rootRect.top,
      right: rootRect.right,
      bottom: rootRect.bottom,
      left: rootRect.left,
    };

    const lineRects: PlacedRect[] = [];
    let endRect: RectLike | null = null;
    let caret: PlacedRect | null = null;
    let labelAnchor: { x: number; y: number } | null = null;

    if (length > 0) {
      const nativePositions = this.quill.selection.rangeToNative(
        new Range(index, length),
      );
      const [startNode, startOffset, endNode, endOffset] = nativePositions;
      if (startNode != null && endNode != null) {
        const nativeRange = this.doc.createRange();
        try {
          nativeRange.setStart(startNode, startOffset);
          nativeRange.setEnd(endNode, endOffset);
        } catch {
          return null;
        }
        const clientRects = Array.from(nativeRange.getClientRects());
        for (const clientRect of clientRects) {
          if (clientRect.height <= 0) continue;
          const clipped = intersectRect(clientRect, clip);
          if (clipped == null || clipped.bottom - clipped.top <= 0) continue;
          lineRects.push({
            left: clipped.left - layerRect.left,
            top: clipped.top - layerRect.top,
            width: clipped.right - clipped.left,
            height: clipped.bottom - clipped.top,
          });
        }
      }

      // The end endpoint caret rect drives follow scrolling.
      const endBounds = this.quill.selection.getBounds(endIndex, 0);
      if (endBounds != null) {
        const clipped = intersectRect(endBounds, clip);
        endRect = clipped ?? {
          top: endBounds.top,
          right: endBounds.right,
          bottom: endBounds.bottom,
          left: endBounds.left,
        };
      }

      const first = lineRects[0];
      if (first != null) {
        labelAnchor = { x: first.left, y: first.top };
      }
    } else {
      const bounds = this.quill.selection.getBounds(index, 0);
      if (bounds != null) {
        const clipped = intersectRect(bounds, clip);
        const source = clipped ?? bounds;
        const x = source.left - layerRect.left;
        const y = source.top - layerRect.top;
        const height = source.bottom - source.top || bounds.height || 18;
        caret = { left: x - 1, top: y, width: 2, height };
        endRect = {
          top: bounds.top,
          right: bounds.right,
          bottom: bounds.bottom,
          left: bounds.left,
        };
        labelAnchor = { x, y };
      }
    }

    if (lineRects.length === 0 && caret == null) return null;
    return { collapsed: length === 0, lineRects, caret, endRect, labelAnchor };
  }

  private paintPeer(peer: PeerState, layout: PeerLayout | null) {
    const group = peer.group;
    group.replaceChildren();
    if (layout == null) return;

    for (const rect of layout.lineRects) {
      const node = this.doc.createElement('div');
      node.className = 'ql-review-follow-range';
      node.dataset.reviewPeerId = peer.peerId;
      node.dataset.reviewKind = 'range';
      node.style.left = `${rect.left}px`;
      node.style.top = `${rect.top}px`;
      node.style.width = `${rect.width}px`;
      node.style.height = `${rect.height}px`;
      node.style.backgroundColor = withAlpha(peer.color, 0.18);
      node.style.boxShadow = `inset 0 0 0 1px ${withAlpha(peer.color, 0.55)}`;
      group.appendChild(node);
    }

    if (layout.caret != null) {
      const caret = this.doc.createElement('div');
      caret.className = 'ql-review-follow-caret';
      caret.dataset.reviewPeerId = peer.peerId;
      caret.dataset.reviewKind = 'caret';
      caret.style.left = `${layout.caret.left}px`;
      caret.style.top = `${layout.caret.top}px`;
      caret.style.width = `${layout.caret.width}px`;
      caret.style.height = `${layout.caret.height}px`;
      caret.style.backgroundColor = peer.color;
      caret.style.boxShadow = `0 0 0 1px ${withAlpha('#ffffff', 0.7)}`;
      group.appendChild(caret);
    }

    if (layout.labelAnchor != null) {
      const label = this.doc.createElement('div');
      label.className = 'ql-review-follow-label';
      label.dataset.reviewPeerId = peer.peerId;
      label.dataset.reviewKind = 'label';
      const dot = this.doc.createElement('span');
      dot.className = 'ql-review-follow-label-dot';
      label.appendChild(dot);
      label.appendChild(this.doc.createTextNode(peer.name));
      label.style.backgroundColor = withAlpha(peer.color, 1);
      group.appendChild(label);

      // Measure after insertion so the pill can be clamped inside the editor
      // scroll viewport rather than the full overlay.
      const labelWidth = label.offsetWidth;
      const labelHeight = label.offsetHeight;
      const rootRect = this.quill.root.getBoundingClientRect();
      const layerRect = this.layer.getBoundingClientRect();
      const viewLeft = rootRect.left - layerRect.left;
      const viewTop = rootRect.top - layerRect.top;
      const viewRight = rootRect.right - layerRect.left;
      const viewBottom = rootRect.bottom - layerRect.top;

      const anchorX = layout.labelAnchor.x;
      const anchorY = layout.labelAnchor.y;
      let x = anchorX;
      let y = anchorY - labelHeight - 4;
      if (y < viewTop + 2) {
        // Not enough room above the line: draw the pill inside the line top.
        y = anchorY + 2;
      }
      x = clamp(
        x,
        viewLeft + 2,
        Math.max(viewLeft + 2, viewRight - labelWidth - 2),
      );
      y = clamp(
        y,
        viewTop + 2,
        Math.max(viewTop + 2, viewBottom - labelHeight - 2),
      );
      label.style.transform = `translate(${Math.round(x)}px, ${Math.round(y)}px)`;
    }
  }

  /**
   * Minimal vertical "nearest" scroll of the editor root so the target range
   * end enters the visible scroll area. Only `scrollTop` is touched; no
   * selection, focus or event synthesis is involved.
   */
  private scrollEndIntoView(end: RectLike) {
    const root = this.quill.root;
    const rootRect = root.getBoundingClientRect();
    // The scroll viewport is the padding box: border top + client height.
    const viewTop = rootRect.top + root.clientTop;
    const viewBottom = rootRect.top + root.clientTop + root.clientHeight;
    const margin = this.cfg.scrollMargin ?? 4;

    if (end.bottom + margin > viewBottom) {
      root.scrollTop += end.bottom + margin - viewBottom;
    } else if (end.top - margin < viewTop) {
      root.scrollTop -= viewTop - (end.top - margin);
    }
  }
}

export default ReviewFollow;
