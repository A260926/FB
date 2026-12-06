import {
  type ClientRectObject,
  type Coords,
  type Dimensions,
  type Padding,
  type Placement,
  type Rect,
  type SideObject,
  type VirtualElement,
  getAlignmentAxis,
  getAxisLength,
  getOppositePlacement,
  getPaddingObject,
  getSide,
  getSideAxis,
  clamp,
  max,
  min,
  rectToClientRect,
} from '@floating-ui/utils';

import {computeCoordsFromPlacement} from './computeCoordsFromPlacement';
import {originSides} from './constants';
import type {Derivable, Middleware, MiddlewareState} from './types';

type Promisable<T> = T | Promise<T>;

/**
 * A rectangle in the same coordinate space as the reference rect passed to
 * `computePosition` (viewport coordinates for the DOM platform before its
 * offset-parent conversion, or the mock/platform coordinate space in tests).
 */
export type JointAnchorRect = Rect;

/**
 * Async/sync measurement result for a single annotation fragment.
 */
export interface JointAnchorFragmentMeasurement {
  /** The fragment's full (union) rectangle. */
  rect?: Rect | undefined;
  /** The fragment's discrete line boxes (e.g. `Range#getClientRects()`). */
  rects?: Array<Rect> | undefined;
  /** Intersection of the fragment's actual scroll/clipping ancestors. */
  clipRect?: Rect | undefined;
  /** Stable identity override. */
  id?: string | number | undefined;
}

/**
 * One discontinuous selected text fragment (for example a single highlighted
 * annotation range on the page). A fragment may itself wrap across several
 * line boxes; every line box is an independent anchor candidate so the blank
 * gap between wrapped lines is never used as the anchor.
 */
export interface JointAnchorFragment {
  /**
   * Stable identity used for tie-break stability across computations.
   * Defaults to the fragment's index in the `fragments` array.
   */
  id?: string | number | undefined;
  /**
   * The fragment's full rectangle (union of its line boxes). Used as a
   * fallback when `rects` is not supplied.
   */
  rect?: Rect | undefined;
  /**
   * The fragment's discrete line boxes, such as the rects returned by
   * `Element#getClientRects()` / `Range#getClientRects()`.
   */
  rects?: Array<Rect> | undefined;
  /**
   * Clipping region formed by intersecting the fragment's actual scroll
   * ancestors. Line boxes are clipped against it to obtain their visible
   * portion. When omitted, the fragment is treated as fully visible.
   */
  clipRect?: Rect | undefined;
  /**
   * Optional async measurement (for example a platform read). Its resolved
   * value takes precedence over the static `rect`/`rects`/`clipRect`.
   */
  measure?: (() => Promisable<JointAnchorFragmentMeasurement>) | undefined;
  /** Opaque source reference (Element, Range, VirtualElement, …). */
  source?: unknown;
}

/** A raw rectangle is accepted as a single-line fragment. */
export type JointAnchorFragmentInput = JointAnchorFragment | Rect;

/**
 * A single visible line box of a fragment — the atomic anchor candidate.
 */
export interface JointAnchorCandidate {
  /** Unique candidate id: `${fragmentId}#${lineIndex}`. */
  id: string;
  /** Stable id of the owning fragment. */
  fragmentId: string;
  /** Index of the owning fragment in the input set. */
  fragmentIndex: number;
  /** Index of the line box within the fragment. */
  lineIndex: number;
  /** Original line box before clipping. */
  lineRect: Rect;
  /** Effective clipping rect of the owning fragment (or `null` if unclipped). */
  clipRect: Rect | null;
  /** Intersection of the line box and its clip region — the anchor geometry. */
  visibleRect: Rect;
  /** Visible area in square pixels. */
  visibleArea: number;
}

/** Arrow geometry hint used by the selector's arrow-aim feasibility check. */
export interface JointAnchorArrowHint {
  /** Arrow length along the alignment axis (e.g. the arrow element width/height). */
  size?: number | undefined;
  /** Padding between the arrow and the floating edges (same semantics as `arrow()`). */
  padding?: Padding | undefined;
}

export interface JointAnchorSelectOptions {
  /** Visible line candidates to choose from. */
  candidates: Array<JointAnchorCandidate>;
  /** Placements to evaluate, in preference order. */
  placements: Array<Placement>;
  /** Floating element dimensions. */
  floating: Dimensions;
  /**
   * Additional collision boundary (the floating element's own clipping
   * boundary and/or a caller-supplied boundary) in the measurement coordinate
   * space. Each candidate is scored against the intersection of its fragment
   * clip rect and this boundary.
   */
  boundary?: Rect | undefined;
  /** Main-axis gutter, matching the numeric `offset()` convention. */
  offset?: number | undefined;
  /** Arrow geometry used for the arrow-aim feasibility ranking. */
  arrow?: JointAnchorArrowHint | undefined;
  /**
   * Previously selected fragment id. Exact score ties prefer it so a slight
   * scroll does not jump the popover to another line/fragment.
   */
  previousFragmentId?: string | number | undefined;
  /**
   * Score tolerance (in overflow pixels) within which the previous fragment
   * is preferred. Defaults to `0` (exact ties only).
   * @default 0
   */
  stabilityTolerance?: number | undefined;
  /** RTL direction (affects aligned placement math). */
  rtl?: boolean | undefined;
}

/** Geometry and score for one (candidate, placement) pair. */
export interface JointAnchorPlacementScore {
  placement: Placement;
  /** Floating top-left coordinates for this placement against the visible line. */
  coords: Coords;
  /** Floating rectangle at `coords`. */
  floatingRect: Rect;
  /** Overflow side offsets against the effective collision boundary. */
  overflow: SideObject;
  /** Sum of positive overflow on all sides (the minimization metric). */
  overflowTotal: number;
  /** Overflow on the placement's main (side) axis. */
  mainOverflow: number;
  /** Point the arrow center would aim at on the reference line. */
  arrowTarget: Coords;
  /** Whether the arrow target lies inside the visible line box. */
  arrowOnFragment: boolean;
  /** Distance (px) the arrow target falls outside the visible line (0 when inside). */
  arrowMiss: number;
}

/** All placement scores for one candidate. */
export interface JointAnchorCandidateScore {
  candidate: JointAnchorCandidate;
  /** The best placement for this candidate under the selection ranking. */
  best: JointAnchorPlacementScore;
  /** Every evaluated placement score, in evaluation order. */
  placements: Array<JointAnchorPlacementScore>;
}

export interface JointAnchorHiddenFragment {
  fragmentId: string;
  fragmentIndex: number;
  reason: 'no-rects' | 'fully-clipped' | 'zero-visible-area';
}

/** Result of {@link selectJointAnchor}. */
export interface JointAnchorSelection {
  /** `false` when every candidate fragment is completely clipped/empty. */
  visible: boolean;
  /** The chosen visible line candidate (undefined when hidden). */
  candidate?: JointAnchorCandidate | undefined;
  /** The stable id of the chosen fragment. */
  fragmentId?: string | undefined;
  /** The chosen placement. */
  placement?: Placement | undefined;
  /** The rect to install as `rects.reference` (the visible line box). */
  referenceRect?: Rect | undefined;
  /** Chosen floating coordinates for the selected placement. */
  coords?: Coords | undefined;
  /** The winning score detail. */
  score?: JointAnchorPlacementScore | undefined;
  /** Scores for every candidate (with their best placement). */
  candidates: Array<JointAnchorCandidateScore>;
  /** Fragments dropped before selection and why. */
  hiddenFragments: Array<JointAnchorHiddenFragment>;
  /** Generation token propagated by the controller, when used. */
  generation?: number | undefined;
}

/** Data written to `middlewareData.jointAnchor`. */
export interface JointAnchorMiddlewareData
  extends Partial<Omit<JointAnchorSelection, 'candidates'>> {
  /**
   * `true` once this run has committed a selection and the lifecycle reset has
   * restarted the middleware chain. The middleware becomes a no-op on later
   * passes of the same `computePosition` call so downstream resets
   * (flip/arrow/inline) never fall back to the union rect.
   */
  committed?: boolean | undefined;
  /**
   * `true` when the fragment set changed while asynchronous measurement was
   * in flight and this run's measurements were discarded.
   */
  stale?: boolean | undefined;
  /** Number of visible anchor candidates evaluated. */
  candidateCount?: number | undefined;
  /** Per-candidate scores (omitted from the merged middleware data by default
   *  to keep the returned payload small; available via the selection object). */
  candidates?: Array<JointAnchorCandidateScore> | undefined;
  /** Explicit hidden flag (all fragments clipped/empty). */
  hidden?: boolean | undefined;
}

export interface JointAnchorOptions {
  /**
   * The discontinuous selected fragments (real Elements/Ranges are turned into
   * rectangles by the DOM adapter; core accepts rects/descriptors directly).
   * Ignored when a {@link JointAnchorController} is provided and `fragments`
   * is omitted.
   */
  fragments?: Array<JointAnchorFragmentInput> | undefined;
  /**
   * Optional controller providing cross-call stability, generation guarding
   * and a VirtualElement-like reference.
   */
  controller?: JointAnchorController | undefined;
  /**
   * Candidate placements to evaluate.
   * @default `[initialPlacement, oppositePlacement]`
   */
  placements?: Array<Placement> | undefined;
  /**
   * Shared collision boundary in the measurement coordinate space (for
   * example a caller-provided viewport rect). The middleware additionally
   * resolves the floating element's own clipping boundary and intersects it.
   */
  boundary?: Rect | undefined;
  /**
   * Main-axis gutter passed to the selector (the real `offset()` middleware
   * still runs afterwards).
   * @default 0
   */
  offset?: number | undefined;
  /** Arrow geometry used for the arrow-aim feasibility ranking. */
  arrow?: JointAnchorArrowHint | undefined;
  /**
   * Overflow tolerance (px) for keeping the previous fragment on near-ties.
   * @default 0
   */
  stabilityTolerance?: number | undefined;
  /** Minimum visible area (px²) for a line candidate to be considered. */
  minVisibleArea?: number | undefined;
  /** RTL direction for aligned placement math; defaults to the platform value. */
  rtl?: boolean | undefined;
  /**
   * Custom asynchronous measurement adapter for fragment sources that are
   * not self-describing. Receives the raw input and the middleware state.
   */
  measureFragment?:
    | ((
        fragment: JointAnchorFragmentInput,
        state: MiddlewareState,
      ) => Promisable<JointAnchorFragmentMeasurement | undefined>)
    | undefined;
  /** Whether the middleware is active (defaults to `true`). */
  enabled?: boolean | undefined;
}

// ---------------------------------------------------------------------------
// Pure geometry
// ---------------------------------------------------------------------------

/** Intersect two rectangles; returns `null` when they do not overlap. */
export function intersectRect(a: Rect, b: Rect): Rect | null {
  const x = max(a.x, b.x);
  const y = max(a.y, b.y);
  const right = min(a.x + a.width, b.x + b.width);
  const bottom = min(a.y + a.height, b.y + b.height);
  const width = right - x;
  const height = bottom - y;
  if (width <= 0 || height <= 0) {
    return null;
  }
  return {x, y, width, height};
}

/** Area of a rect (negative/zero dimensions count as zero). */
export function rectArea(rect: Rect): number {
  return max(0, rect.width) * max(0, rect.height);
}

/** Whether a point lies inside a rect, with an optional tolerance. */
export function pointInRect(point: Coords, rect: Rect, tolerance = 0): boolean {
  return (
    point.x >= rect.x - tolerance &&
    point.x <= rect.x + rect.width + tolerance &&
    point.y >= rect.y - tolerance &&
    point.y <= rect.y + rect.height + tolerance
  );
}

/**
 * Overflow side offsets in the same convention as `detectOverflow`:
 * positive values mean the floating rect overflows the boundary on that side.
 */
export function getRectOverflow(floating: Rect, boundary: Rect): SideObject {
  return {
    top: boundary.y - floating.y,
    bottom: floating.y + floating.height - (boundary.y + boundary.height),
    left: boundary.x - floating.x,
    right: floating.x + floating.width - (boundary.x + boundary.width),
  };
}

/** Distance from a point to the outside of a rect (0 when inside). */
export function pointRectMiss(point: Coords, rect: Rect): number {
  const dx =
    point.x < rect.x
      ? rect.x - point.x
      : point.x > rect.x + rect.width
        ? point.x - (rect.x + rect.width)
        : 0;
  const dy =
    point.y < rect.y
      ? rect.y - point.y
      : point.y > rect.y + rect.height
        ? point.y - (rect.y + rect.height)
        : 0;
  return max(dx, dy);
}

function normalizeFragment(
  input: JointAnchorFragmentInput,
  index: number,
): JointAnchorFragment {
  // A bare rectangle is shorthand for a single-line fragment.
  if (
    typeof (input as Rect).width === 'number' &&
    typeof (input as Rect).height === 'number' &&
    !('rect' in input) &&
    !('rects' in input) &&
    !('measure' in input)
  ) {
    return {id: index, rect: input as Rect};
  }
  const fragment = input as JointAnchorFragment;
  return {id: fragment.id ?? index, ...fragment};
}

/**
 * Resolve static fragment descriptors into visible line candidates.
 * Fully clipped / empty fragments are reported in `hiddenFragments`.
 */
export function buildJointAnchorCandidates(
  inputs: Array<JointAnchorFragmentInput>,
  defaults: {
    clipRect?: Rect | undefined;
    minVisibleArea?: number | undefined;
  } = {},
): {
  candidates: Array<JointAnchorCandidate>;
  hiddenFragments: Array<JointAnchorHiddenFragment>;
} {
  const minVisibleArea = defaults.minVisibleArea ?? 0;
  const candidates: Array<JointAnchorCandidate> = [];
  const hiddenFragments: Array<JointAnchorHiddenFragment> = [];

  inputs.forEach((input, fragmentIndex) => {
    const fragment = normalizeFragment(input, fragmentIndex);
    const fragmentId = String(fragment.id ?? fragmentIndex);
    const clipRect = fragment.clipRect ?? defaults.clipRect ?? null;

    const lineRects: Array<Rect> =
      fragment.rects && fragment.rects.length > 0
        ? fragment.rects
        : fragment.rect
          ? [fragment.rect]
          : [];

    if (lineRects.length === 0) {
      hiddenFragments.push({
        fragmentId,
        fragmentIndex,
        reason: 'no-rects',
      });
      return;
    }

    let producedVisible = false;
    lineRects.forEach((lineRect, lineIndex) => {
      const visibleRect = clipRect
        ? intersectRect(lineRect, clipRect)
        : lineRect;

      if (!visibleRect) {
        // This line is completely outside the fragment's clip region.
        return;
      }

      if (rectArea(visibleRect) <= minVisibleArea) {
        return;
      }

      producedVisible = true;
      candidates.push({
        id: `${fragmentId}#${lineIndex}`,
        fragmentId,
        fragmentIndex,
        lineIndex,
        lineRect,
        clipRect,
        visibleRect,
        visibleArea: rectArea(visibleRect),
      });
    });

    if (!producedVisible) {
      hiddenFragments.push({
        fragmentId,
        fragmentIndex,
        reason: clipRect ? 'fully-clipped' : 'zero-visible-area',
      });
    }
  });

  return {candidates, hiddenFragments};
}

/**
 * Compute the arrow aim for a candidate/placement pair using the same
 * centering/clamping rules as the `arrow()` middleware. `coords` is the
 * floating origin already computed for the placement. The real `arrow()`
 * middleware remains authoritative for rendering; this is the selector's
 * feasibility estimate so arrow targeting can drive anchor choice.
 */
export function computeArrowAim(
  referenceRect: Rect,
  placement: Placement,
  floating: Dimensions,
  coords: Coords,
  arrow: JointAnchorArrowHint | undefined,
): {target: Coords; arrowOnFragment: boolean; arrowMiss: number} {
  const arrowSize = max(0, arrow?.size ?? 0);
  const paddingObject = getPaddingObject(arrow?.padding ?? 0);
  const alignmentAxis = getAlignmentAxis(placement);
  const length = getAxisLength(alignmentAxis);
  const isYAxis = alignmentAxis === 'y';
  const minProp = isYAxis ? 'top' : 'left';
  const maxProp = isYAxis ? 'bottom' : 'right';
  const clientSize = floating[length];

  // Mirrors arrow.ts: center the arrow on the reference projection, then
  // clamp it inside the floating element.
  const endDiff =
    referenceRect[length] +
    referenceRect[alignmentAxis] -
    coords[alignmentAxis] -
    floating[length];
  const startDiff = coords[alignmentAxis] - referenceRect[alignmentAxis];
  const centerToReference = endDiff / 2 - startDiff / 2;

  const largestPossiblePadding = clientSize / 2 - arrowSize / 2 - 1;
  const minPadding = min(paddingObject[minProp], largestPossiblePadding);
  const maxPadding = min(paddingObject[maxProp], largestPossiblePadding);
  const maxOffset = clientSize - arrowSize - maxPadding;
  const center = clientSize / 2 - arrowSize / 2 + centerToReference;
  const arrowOffset = clamp(minPadding, center, maxOffset);

  const arrowCenterOnAlignment =
    coords[alignmentAxis] + arrowOffset + arrowSize / 2;

  // The arrow tip points at the reference edge on the side axis.
  const side = getSide(placement);
  const referenceSideCoordinate =
    side === 'top'
      ? referenceRect.y
      : side === 'bottom'
        ? referenceRect.y + referenceRect.height
        : side === 'left'
          ? referenceRect.x
          : referenceRect.x + referenceRect.width;

  const target: Coords =
    alignmentAxis === 'x'
      ? {x: arrowCenterOnAlignment, y: referenceSideCoordinate}
      : {x: referenceSideCoordinate, y: arrowCenterOnAlignment};

  const miss = pointRectMiss(target, referenceRect);
  return {target, arrowOnFragment: miss <= 0.5, arrowMiss: miss};
}

function scorePlacement(
  candidate: JointAnchorCandidate,
  placement: Placement,
  options: JointAnchorSelectOptions,
): JointAnchorPlacementScore {
  const {floating, boundary, offset = 0, arrow, rtl = false} = options;

  const coords = computeCoordsFromPlacement(
    {reference: candidate.visibleRect, floating: {x: 0, y: 0, ...floating}},
    placement,
    rtl,
  );

  // Numeric `offset()` moves the floating away from the reference along the
  // side axis (`originSides` flip the sign for top/left placements).
  const sideAxis = getSideAxis(placement);
  const side = getSide(placement);
  if (offset) {
    coords[sideAxis] += offset * (originSides.has(side) ? -1 : 1);
  }

  const floatingRect: Rect = {
    x: coords.x,
    y: coords.y,
    width: floating.width,
    height: floating.height,
  };

  const scoreBoundary: Rect | null = (() => {
    const clip = candidate.clipRect;
    if (clip && boundary) {
      return intersectRect(clip, boundary) ?? clip;
    }
    return clip ?? boundary ?? null;
  })();

  const overflow: SideObject = scoreBoundary
    ? getRectOverflow(floatingRect, scoreBoundary)
    : {top: 0, bottom: 0, left: 0, right: 0};

  const overflowTotal =
    max(0, overflow.top) +
    max(0, overflow.bottom) +
    max(0, overflow.left) +
    max(0, overflow.right);
  const mainOverflow = overflow[side];

  const aim = computeArrowAim(
    candidate.visibleRect,
    placement,
    floating,
    coords,
    arrow,
  );

  return {
    placement,
    coords: {...coords},
    floatingRect,
    overflow,
    overflowTotal: roundToMicro(overflowTotal),
    mainOverflow: roundToMicro(mainOverflow),
    arrowTarget: aim.target,
    arrowOnFragment: aim.arrowOnFragment,
    arrowMiss: roundToMicro(aim.arrowMiss),
  };
}

function roundToMicro(value: number): number {
  return Math.round(value * 1e6) / 1e6;
}

/**
 * Select the joint anchor: first require the arrow to land on a visible line
 * box, then minimize floating overflow across candidate placements; exact
 * (or within `stabilityTolerance`) ties prefer the previously selected
 * fragment, and otherwise the earliest candidate/placement wins.
 */
export function selectJointAnchor(
  options: JointAnchorSelectOptions,
): JointAnchorSelection {
  const {
    candidates,
    placements,
    previousFragmentId,
    stabilityTolerance = 0,
  } = options;

  if (candidates.length === 0 || placements.length === 0) {
    return {visible: false, candidates: [], hiddenFragments: []};
  }

  const candidateScores: Array<JointAnchorCandidateScore> = candidates.map(
    (candidate) => {
      const placementScores = placements.map((placement) =>
        scorePlacement(candidate, placement, options),
      );
      const best = [...placementScores].sort(compareScoreTuple)[0];
      return {candidate, best, placements: placementScores};
    },
  );

  // Enumerate every (candidate, placement) pair with stable indices so the
  // tie-break order is deterministic.
  const pairs = candidateScores.flatMap((cs, candidateOrder) =>
    cs.placements.map((score, placementOrder) => ({
      cs,
      score,
      candidateOrder,
      placementOrder,
    })),
  );

  pairs.sort(comparePair);
  const bestPair = pairs[0];

  // Stability: among pairs tied with the global best on arrow feasibility and
  // overflow metrics, prefer the fragment used last time. This keeps the
  // popover on the same line across slight scroll.
  const bestArrowRank = arrowRank(bestPair.score);
  const bestOverflow = bestPair.score.overflowTotal;
  const tiedPairs = pairs.filter((p) => {
    return (
      arrowRank(p.score) === bestArrowRank &&
      p.score.overflowTotal <= bestOverflow + stabilityTolerance + 1e-9
    );
  });

  let chosen = bestPair;
  if (previousFragmentId !== undefined && previousFragmentId !== null) {
    const previousKey = String(previousFragmentId);
    const previousPair = tiedPairs.find(
      (p) => p.cs.candidate.fragmentId === previousKey,
    );
    if (previousPair) {
      chosen = previousPair;
    }
  }

  const {cs, score} = chosen;
  return {
    visible: true,
    candidate: cs.candidate,
    fragmentId: cs.candidate.fragmentId,
    placement: score.placement,
    referenceRect: cs.candidate.visibleRect,
    coords: score.coords,
    score,
    candidates: candidateScores,
    hiddenFragments: [],
  };
}

function arrowRank(score: JointAnchorPlacementScore): number {
  return score.arrowOnFragment ? 0 : 1;
}

function compareScoreTuple(
  a: JointAnchorPlacementScore,
  b: JointAnchorPlacementScore,
): number {
  return (
    compareNumbers(arrowRank(a), arrowRank(b)) ||
    compareNumbers(a.overflowTotal, b.overflowTotal) ||
    compareNumbers(a.mainOverflow, b.mainOverflow) ||
    compareNumbers(a.arrowMiss, b.arrowMiss)
  );
}

function comparePair(
  a: {
    score: JointAnchorPlacementScore;
    candidateOrder: number;
    placementOrder: number;
  },
  b: {
    score: JointAnchorPlacementScore;
    candidateOrder: number;
    placementOrder: number;
  },
): number {
  return (
    compareScoreTuple(a.score, b.score) ||
    compareNumbers(a.candidateOrder, b.candidateOrder) ||
    compareNumbers(a.placementOrder, b.placementOrder)
  );
}

function compareNumbers(a: number, b: number): number {
  return a < b ? -1 : a > b ? 1 : 0;
}

/** Intersect two optional boundaries; returns `undefined` when both absent. */
export function combineBoundaries(
  ...rects: Array<Rect | undefined>
): Rect | undefined {
  let combined: Rect | undefined;
  for (const rect of rects) {
    if (!rect) {
      continue;
    }
    combined = combined ? intersectRect(combined, rect) ?? combined : rect;
  }
  return combined;
}

/**
 * Resolve async fragment measurements and normalize every input into a
 * descriptor with concrete rects.
 */
export async function resolveJointAnchorFragments(
  inputs: Array<JointAnchorFragmentInput>,
  state: MiddlewareState | undefined,
  measureFragment?: JointAnchorOptions['measureFragment'],
): Promise<Array<JointAnchorFragment>> {
  return Promise.all(
    inputs.map(async (input, index) => {
      const fragment = normalizeFragment(input, index);

      let measurement: JointAnchorFragmentMeasurement | undefined;
      if (fragment.measure) {
        measurement = await fragment.measure();
      } else if (measureFragment) {
        measurement = await measureFragment(input, state as MiddlewareState);
      }

      if (!measurement) {
        return fragment;
      }

      return {
        ...fragment,
        id: measurement.id ?? fragment.id,
        rect: measurement.rect ?? fragment.rect,
        rects: measurement.rects ?? fragment.rects,
        clipRect: measurement.clipRect ?? fragment.clipRect,
      };
    }),
  );
}

// ---------------------------------------------------------------------------
// Controller (stability + generation + reference)
// ---------------------------------------------------------------------------

/**
 * Stateful owner of a joint anchor set. It keeps the last selected fragment id
 * for tie stability, a generation counter used to discard stale asynchronous
 * measurements, and a VirtualElement-like reference for the positioning
 * pipeline.
 */
export class JointAnchorController {
  private fragments: Array<JointAnchorFragmentInput>;
  private generationValue = 0;
  private lastSelectedFragmentId: string | undefined;
  private committedSelection: JointAnchorSelection | undefined;
  private committedRects: Array<Rect> = [];

  /** VirtualElement-like reference consumed by `computePosition`. */
  readonly reference: VirtualElement;

  constructor(fragments: Array<JointAnchorFragmentInput> = []) {
    this.fragments = fragments;
    this.reference = {
      getBoundingClientRect: (): ClientRectObject => {
        const rects = this.getReferenceLineRects();
        if (rects.length === 0) {
          return rectToClientRect({x: 0, y: 0, width: 0, height: 0});
        }
        // Union fallback only used before the first committed selection.
        const first = rects[0];
        let left = first.x;
        let top = first.y;
        let right = first.x + first.width;
        let bottom = first.y + first.height;
        for (const rect of rects.slice(1)) {
          left = min(left, rect.x);
          top = min(top, rect.y);
          right = max(right, rect.x + rect.width);
          bottom = max(bottom, rect.y + rect.height);
        }
        return rectToClientRect({
          x: left,
          y: top,
          width: right - left,
          height: bottom - top,
        });
      },
      getClientRects: (): Array<ClientRectObject> =>
        this.getReferenceLineRects().map(rectToClientRect),
    };
  }

  /** Replace the fragment set and bump the measurement generation. */
  setFragments(fragments: Array<JointAnchorFragmentInput>): void {
    this.fragments = fragments;
    this.generationValue++;
    this.committedSelection = undefined;
    this.committedRects = [];
  }

  getFragments(): Array<JointAnchorFragmentInput> {
    return this.fragments;
  }

  /** Current generation; every set change increments it. */
  getGeneration(): number {
    return this.generationValue;
  }

  /** Id of the fragment selected by the most recent committed selection. */
  getLastSelectedFragmentId(): string | undefined {
    return this.lastSelectedFragmentId;
  }

  /** Remember a fragment as the stability anchor (called on commit). */
  remember(fragmentId: string | number): void {
    this.lastSelectedFragmentId = String(fragmentId);
  }

  getCommittedSelection(): JointAnchorSelection | undefined {
    return this.committedSelection;
  }

  /** Commit a selection: remember its fragment and update the reference. */
  commit(selection: JointAnchorSelection): void {
    this.committedSelection = selection;
    if (selection.fragmentId !== undefined) {
      this.remember(selection.fragmentId);
    }
    if (selection.referenceRect) {
      this.committedRects = [selection.referenceRect];
    }
  }

  private getReferenceLineRects(): Array<Rect> {
    if (this.committedRects.length > 0) {
      return this.committedRects;
    }
    // Best-effort synchronous view of statically described fragments.
    const {candidates} = buildJointAnchorCandidates(this.fragments);
    return candidates.map((candidate) => candidate.visibleRect);
  }

  /**
   * Run a generation-guarded locate against the controller's current fragment
   * set. If the set changes while measurements are in flight, the stale
   * result is discarded and `null` is returned (the caller should locate again
   * against the newest generation).
   */
  async locate(
    options: Omit<JointAnchorOptions, 'fragments' | 'controller'> & {
      placements: Array<Placement>;
      floating: Dimensions;
    },
  ): Promise<JointAnchorSelection | null> {
    const generation = this.generationValue;
    const resolved = await resolveJointAnchorFragments(
      this.fragments,
      undefined,
      options.measureFragment,
    );
    if (this.generationValue !== generation) {
      return null;
    }

    const {candidates, hiddenFragments} = buildJointAnchorCandidates(resolved, {
      minVisibleArea: options.minVisibleArea,
    });

    const selection = selectJointAnchor({
      candidates,
      placements: options.placements,
      floating: options.floating,
      boundary: options.boundary,
      offset: options.offset,
      arrow: options.arrow,
      previousFragmentId: this.lastSelectedFragmentId,
      stabilityTolerance: options.stabilityTolerance,
      rtl: options.rtl,
    });
    selection.hiddenFragments = hiddenFragments;
    selection.generation = generation;

    if (selection.visible) {
      this.commit(selection);
    }
    return selection;
  }
}

/** Default candidate placements: the configured placement then its opposite. */
export function getJointPlacementCandidates(
  initialPlacement: Placement,
): Array<Placement> {
  const opposite = getOppositePlacement(initialPlacement);
  return initialPlacement === opposite
    ? [initialPlacement]
    : [initialPlacement, opposite];
}

/**
 * Joint anchor positioning middleware.
 *
 * Evaluates a set of discontinuous fragments (real Elements/Ranges are
 * measured into rectangles by the DOM adapter), picks a single visible line
 * box as the anchor — never the union bounding rect — ranks
 * `(fragment, placement)` pairs with arrow visibility first and overflow
 * minimization second, keeps the previous fragment on ties, and commits the
 * chosen visible rect into the shared `rects` so `offset`/`flip`/`shift`/
 * `arrow`/`inline` all evaluate against the same selected fragment across
 * lifecycle resets.
 */
export const jointAnchor = (
  options: JointAnchorOptions | Derivable<JointAnchorOptions> = {},
): Middleware => ({
  name: 'jointAnchor',
  options,
  async fn(state: MiddlewareState) {
    const resolvedOptions =
      typeof options === 'function' ? options(state) : options;
    const {
      controller,
      placements,
      boundary,
      offset = 0,
      arrow,
      stabilityTolerance = 0,
      minVisibleArea,
      measureFragment,
      rtl: rtlOption,
      enabled = true,
    } = resolvedOptions;

    if (!enabled) {
      return {};
    }

    // Re-entry after this middleware's own reset (or a downstream reset that
    // restarts the chain): the committed rect is already in `state.rects`, so
    // do not re-select and never replace it with the union rect.
    if (state.middlewareData.jointAnchor?.committed) {
      return {};
    }

    const fragmentsInput =
      resolvedOptions.fragments ?? controller?.getFragments() ?? [];

    const generation = controller?.getGeneration();
    const resolvedFragments = await resolveJointAnchorFragments(
      fragmentsInput,
      state,
      measureFragment,
    );

    // The fragment set changed while asynchronous measurement was running;
    // discard every result from this stale generation.
    if (
      controller &&
      generation !== undefined &&
      controller.getGeneration() !== generation
    ) {
      return {
        data: {
          stale: true,
          generation,
          candidateCount: 0,
        } satisfies JointAnchorMiddlewareData,
      };
    }

    const {candidates, hiddenFragments} = buildJointAnchorCandidates(
      resolvedFragments,
      {minVisibleArea},
    );

    // The floating element's own clipping boundary participates in the
    // collision calculation alongside the caller boundary and each
    // fragment's scroll-ancestor clip.
    let floatingClip: Rect | undefined;
    if (state.platform.getClippingRect) {
      try {
        floatingClip = await state.platform.getClippingRect({
          element: state.elements.floating,
          boundary: 'clippingAncestors',
          rootBoundary: 'viewport',
          strategy: state.strategy,
        });
      } catch {
        floatingClip = undefined;
      }
    }

    const sharedBoundary = combineBoundaries(boundary, floatingClip);

    const candidatePlacements =
      placements ?? getJointPlacementCandidates(state.initialPlacement);

    const rtl =
      rtlOption ??
      (await state.platform.isRTL?.(state.elements.floating)) ??
      false;

    const selection = selectJointAnchor({
      candidates,
      placements: candidatePlacements,
      floating: state.rects.floating,
      boundary: sharedBoundary,
      offset,
      arrow,
      previousFragmentId: controller?.getLastSelectedFragmentId(),
      stabilityTolerance,
      rtl,
    });
    selection.hiddenFragments = hiddenFragments;
    selection.generation = generation;

    if (!selection.visible || !selection.referenceRect) {
      // Explicit hidden result: callers render nothing (or a hidden state)
      // based on `middlewareData.jointAnchor.hidden`.
      return {
        data: {
          visible: false,
          hidden: true,
          committed: false,
          fragmentId: undefined,
          placement: undefined,
          referenceRect: undefined,
          candidateCount: candidates.length,
          hiddenFragments,
          generation,
        } satisfies JointAnchorMiddlewareData,
      };
    }

    // Convert the chosen measurement-space line rect into the platform's
    // working rectangle space (the DOM platform converts viewport rects to
    // offset-parent-relative coords), exactly like `inline()` does.
    const clientRect = rectToClientRect(selection.referenceRect);
    const committedRects = await state.platform.getElementRects({
      reference: {
        getBoundingClientRect: () => clientRect,
        getClientRects: () => [clientRect],
      },
      floating: state.elements.floating,
      strategy: state.strategy,
    });

    controller?.commit(selection);

    return {
      reset: {
        placement: selection.placement,
        rects: committedRects,
      },
      data: {
        ...selection,
        committed: true,
        hidden: false,
        candidateCount: candidates.length,
        generation,
        // Keep the merged middleware payload compact; full per-candidate
        // scores remain available on the controller/selection object.
        candidates: undefined,
      } satisfies JointAnchorMiddlewareData,
    };
  },
});
